#include "Renderer.h"

#include <wincodec.h>

#pragma comment(lib, "windowscodecs.lib")

using Microsoft::WRL::ComPtr;

// =============================================================================
// テクスチャ
//
// DirectX 11 では DirectXTK の WICTextureLoader が全部やってくれていた。
// DirectX 12 では自分で:
//   1. WIC(Windows の画像読み込み機能)で PNG / JPG を RGBA の画素に直す
//   2. DEFAULT ヒープに画像(リソース)を作り、画素をコピーする
//   3. SRV(シェーダーから読むためのビュー)をディスクリプタヒープに置く
// =============================================================================
bool Renderer::CreateTextureRGBA8(unsigned int width, unsigned int height, const void* pixels, bool srgb,
	std::shared_ptr<Texture>& outTexture)
{
	outTexture.reset();
	if (m_Device == nullptr || pixels == nullptr || width == 0 || height == 0)
	{
		return false;
	}
	const DXGI_FORMAT format = srgb ? DXGI_FORMAT_R8G8B8A8_UNORM_SRGB : DXGI_FORMAT_R8G8B8A8_UNORM;

	auto texture = std::make_shared<Texture>();
	texture->width = width;
	texture->height = height;

	D3D12_HEAP_PROPERTIES heap{};
	heap.Type = D3D12_HEAP_TYPE_DEFAULT;
	D3D12_RESOURCE_DESC desc{};
	desc.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
	desc.Width = width;
	desc.Height = height;
	desc.DepthOrArraySize = 1;
	desc.MipLevels = 1; // DirectX 11 のときと同じく、縮小画像(ミップマップ)は作らない
	desc.Format = format;
	desc.SampleDesc.Count = 1;
	desc.Layout = D3D12_TEXTURE_LAYOUT_UNKNOWN;
	if (FAILED(m_Device->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &desc,
		D3D12_RESOURCE_STATE_COPY_DEST, nullptr, IID_PPV_ARGS(&texture->resource))))
	{
		return false;
	}
	if (!UploadImmediately(texture->resource.Get(), pixels, static_cast<size_t>(width) * height * 4,
		D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE, true))
	{
		return false;
	}

	// SRV をヒープの空いている場所に作る
	const UINT index = AllocateSrvIndex();
	D3D12_CPU_DESCRIPTOR_HANDLE cpu = m_SrvHeap->GetCPUDescriptorHandleForHeapStart();
	cpu.ptr += static_cast<SIZE_T>(index) * m_SrvDescriptorSize;
	D3D12_SHADER_RESOURCE_VIEW_DESC srvDesc{};
	srvDesc.Format = format;
	srvDesc.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
	srvDesc.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
	srvDesc.Texture2D.MipLevels = 1;
	m_Device->CreateShaderResourceView(texture->resource.Get(), &srvDesc, cpu);

	texture->gpuHandle = m_SrvHeap->GetGPUDescriptorHandleForHeapStart();
	texture->gpuHandle.ptr += static_cast<UINT64>(index) * m_SrvDescriptorSize;
	outTexture = texture;
	return true;
}

namespace
{
	IWICImagingFactory* GetWicFactory()
	{
		// COM の終了(CoUninitialize)より後に解放すると落ちるので、わざと解放しない(終了時に OS が片付ける)
		static IWICImagingFactory* factory = nullptr;
		if (factory == nullptr)
		{
			CoCreateInstance(CLSID_WICImagingFactory2, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&factory));
		}
		return factory;
	}

	// 画像が sRGB の色で保存されているか。DirectXTK(DirectX 11 のときに使っていた読み込み)と同じ調べ方にして、
	// 移行の前後で色の見え方が変わらないようにしている。
	//   PNG: sRGB チャンクがある、または gAMA が 1/2.2(45455)
	//   それ以外(JPG など): メタデータの色空間が sRGB(1)
	bool IsSrgb(IWICBitmapFrameDecode* frame)
	{
		ComPtr<IWICMetadataQueryReader> reader;
		if (FAILED(frame->GetMetadataQueryReader(&reader)))
		{
			return false;
		}
		GUID container{};
		if (FAILED(reader->GetContainerFormat(&container)))
		{
			return false;
		}
		bool srgb = false;
		PROPVARIANT value;
		PropVariantInit(&value);
		if (container == GUID_ContainerFormatPng)
		{
			if (SUCCEEDED(reader->GetMetadataByName(L"/sRGB/RenderingIntent", &value)) && value.vt == VT_UI1)
			{
				srgb = true;
			}
			else
			{
				PropVariantClear(&value);
				if (SUCCEEDED(reader->GetMetadataByName(L"/gAMA/ImageGamma", &value)) && value.vt == VT_UI4)
				{
					srgb = value.uintVal == 45455;
				}
			}
		}
		else if (SUCCEEDED(reader->GetMetadataByName(L"System.Image.ColorSpace", &value)) && value.vt == VT_UI2)
		{
			srgb = value.uiVal == 1;
		}
		PropVariantClear(&value);
		return srgb;
	}

	// 1 枚目の画像を RGBA 8bit の画素に直す
	HRESULT DecodeToRgba(IWICBitmapDecoder* decoder, std::vector<uint8_t>& pixels, UINT& width, UINT& height, bool& srgb)
	{
		ComPtr<IWICBitmapFrameDecode> frame;
		HRESULT hr = decoder->GetFrame(0, &frame);
		if (FAILED(hr)) return hr;
		hr = frame->GetSize(&width, &height);
		if (FAILED(hr)) return hr;
		srgb = IsSrgb(frame.Get());

		ComPtr<IWICFormatConverter> converter;
		hr = GetWicFactory()->CreateFormatConverter(&converter);
		if (FAILED(hr)) return hr;
		hr = converter->Initialize(frame.Get(), GUID_WICPixelFormat32bppRGBA, WICBitmapDitherTypeNone,
			nullptr, 0.0, WICBitmapPaletteTypeMedianCut);
		if (FAILED(hr)) return hr;

		const UINT stride = width * 4;
		pixels.resize(static_cast<size_t>(stride) * height);
		return converter->CopyPixels(nullptr, stride, static_cast<UINT>(pixels.size()), pixels.data());
	}
}

HRESULT Renderer::CreateTextureFromFile(const wchar_t* path, std::shared_ptr<Texture>& outTexture)
{
	outTexture.reset();
	IWICImagingFactory* factory = GetWicFactory();
	if (factory == nullptr) return E_FAIL;
	ComPtr<IWICBitmapDecoder> decoder;
	HRESULT hr = factory->CreateDecoderFromFilename(path, nullptr, GENERIC_READ,
		WICDecodeMetadataCacheOnDemand, &decoder);
	if (FAILED(hr)) return hr;

	std::vector<uint8_t> pixels;
	UINT width = 0, height = 0;
	bool srgb = false;
	hr = DecodeToRgba(decoder.Get(), pixels, width, height, srgb);
	if (FAILED(hr)) return hr;
	return CreateTextureRGBA8(width, height, pixels.data(), srgb, outTexture) ? S_OK : E_FAIL;
}

HRESULT Renderer::CreateTextureFromMemory(const uint8_t* data, size_t size, std::shared_ptr<Texture>& outTexture)
{
	outTexture.reset();
	IWICImagingFactory* factory = GetWicFactory();
	if (factory == nullptr || data == nullptr || size == 0) return E_FAIL;
	ComPtr<IWICStream> stream;
	HRESULT hr = factory->CreateStream(&stream);
	if (FAILED(hr)) return hr;
	hr = stream->InitializeFromMemory(const_cast<BYTE*>(data), static_cast<DWORD>(size));
	if (FAILED(hr)) return hr;
	ComPtr<IWICBitmapDecoder> decoder;
	hr = factory->CreateDecoderFromStream(stream.Get(), nullptr, WICDecodeMetadataCacheOnDemand, &decoder);
	if (FAILED(hr)) return hr;

	std::vector<uint8_t> pixels;
	UINT width = 0, height = 0;
	bool srgb = false;
	hr = DecodeToRgba(decoder.Get(), pixels, width, height, srgb);
	if (FAILED(hr)) return hr;
	return CreateTextureRGBA8(width, height, pixels.data(), srgb, outTexture) ? S_OK : E_FAIL;
}
