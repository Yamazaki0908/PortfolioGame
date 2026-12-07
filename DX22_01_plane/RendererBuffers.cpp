#include "Renderer.h"

#include <cstring>
#include <vector>

using Microsoft::WRL::ComPtr;

// =============================================================================
// GPU のメモリの種類
//
//   UPLOAD ヒープ  … CPU から書き込めて、GPU からも読める。ただし GPU から読むのは遅い
//   DEFAULT ヒープ … GPU だけが使う速いメモリ。CPU からは直接書けない
//
// 中身が変わらない頂点・インデックス・テクスチャは DEFAULT に置く(UPLOAD に書いて GPU にコピーさせる)。
// 毎フレーム変わる小さなデータ(行列・ライト・デバッグ線)は、UPLOAD のリングバッファに直接書く。
// =============================================================================

// 一時データ置き場: kFrameCount 枚ぶんを 1 つの UPLOAD バッファにまとめ、ずっと Map したままにしておく。
// フレーム i は [i * kUploadRingSize, (i + 1) * kUploadRingSize) の範囲を前から順に使う。
// GPU がそのフレームを描き終えたこと(フェンス)を DrawStart で待ってから、最初から使い直す。
HRESULT Renderer::CreateUploadRing()
{
	D3D12_HEAP_PROPERTIES heap{};
	heap.Type = D3D12_HEAP_TYPE_UPLOAD;
	D3D12_RESOURCE_DESC desc{};
	desc.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
	desc.Width = kUploadRingSize * kFrameCount;
	desc.Height = 1;
	desc.DepthOrArraySize = 1;
	desc.MipLevels = 1;
	desc.SampleDesc.Count = 1;
	desc.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
	HRESULT hr = m_Device->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &desc,
		D3D12_RESOURCE_STATE_GENERIC_READ, nullptr, IID_PPV_ARGS(&m_UploadRing));
	if (FAILED(hr)) return hr;

	D3D12_RANGE noRead{ 0, 0 }; // CPU からは読まない
	hr = m_UploadRing->Map(0, &noRead, reinterpret_cast<void**>(&m_UploadRingCpu));
	if (FAILED(hr)) return hr;
	m_UploadRingGpu = m_UploadRing->GetGPUVirtualAddress();
	return S_OK;
}

D3D12_GPU_VIRTUAL_ADDRESS Renderer::UploadTransient(const void* data, size_t byteSize, size_t alignment)
{
	if (m_UploadRingCpu == nullptr || data == nullptr || byteSize == 0)
	{
		return 0;
	}
	const size_t frameEnd = static_cast<size_t>(m_FrameIndex + 1) * kUploadRingSize;
	const size_t start = (m_UploadRingOffset + alignment - 1) / alignment * alignment;
	if (start + byteSize > frameEnd)
	{
		// 1 フレームで使う量が多すぎる。描くのをやめる(落ちるよりはまし)
		if (!m_UploadRingOverflowReported)
		{
			OutputDebugStringA("Upload ring is full this frame\n");
			m_UploadRingOverflowReported = true;
		}
		return 0;
	}
	std::memcpy(m_UploadRingCpu + start, data, byteSize);
	m_UploadRingOffset = start + byteSize;
	return m_UploadRingGpu + start;
}

bool Renderer::CreateStaticBuffer(const void* data, size_t byteSize, ComPtr<ID3D12Resource>& outBuffer)
{
	outBuffer.Reset();
	if (data == nullptr || byteSize == 0)
	{
		return false;
	}
	D3D12_HEAP_PROPERTIES heap{};
	heap.Type = D3D12_HEAP_TYPE_DEFAULT;
	D3D12_RESOURCE_DESC desc{};
	desc.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
	desc.Width = byteSize;
	desc.Height = 1;
	desc.DepthOrArraySize = 1;
	desc.MipLevels = 1;
	desc.SampleDesc.Count = 1;
	desc.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
	// バッファは COMMON で作れば、コピー先にも頂点・インデックスとしても自動で使い方が切り替わる
	if (FAILED(m_Device->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &desc,
		D3D12_RESOURCE_STATE_COMMON, nullptr, IID_PPV_ARGS(&outBuffer))))
	{
		MessageBoxA(nullptr, "CreateCommittedResource(buffer) error", "Error", MB_OK);
		return false;
	}
	if (!UploadImmediately(outBuffer.Get(), data, byteSize, D3D12_RESOURCE_STATE_COMMON, false))
	{
		outBuffer.Reset();
		return false;
	}
	return true;
}

// データを UPLOAD ヒープに書き、そこから destination(DEFAULT ヒープ)へ GPU にコピーさせる。
// 読み込みのときにだけ使うので、わかりやすさを優先して、コピーが終わるまでその場で待つ。
bool Renderer::UploadImmediately(ID3D12Resource* destination, const void* data, size_t byteSize,
	D3D12_RESOURCE_STATES finalState, bool isTexture)
{
	const D3D12_RESOURCE_DESC destDesc = destination->GetDesc();
	// テクスチャはミップの数だけ「サブリソース」がある(ミップなしなら 1 つ)
	const UINT subresourceCount = isTexture ? destDesc.MipLevels : 1;
	std::vector<D3D12_PLACED_SUBRESOURCE_FOOTPRINT> footprints(subresourceCount);
	std::vector<UINT> rowCounts(subresourceCount);
	std::vector<UINT64> rowBytes(subresourceCount);
	UINT64 uploadSize = byteSize;
	if (isTexture)
	{
		// テクスチャは 1 行の長さを 256 バイト単位にそろえて置く決まりがあるので、置き方を聞く
		m_Device->GetCopyableFootprints(&destDesc, 0, subresourceCount, 0,
			footprints.data(), rowCounts.data(), rowBytes.data(), &uploadSize);

		// data の大きさが全ミップぶんあるか確かめる(足りないと範囲外を読んでしまう)
		size_t needed = 0;
		for (UINT i = 0; i < subresourceCount; ++i)
		{
			needed += static_cast<size_t>(rowBytes[i]) * rowCounts[i];
		}
		if (needed > byteSize)
		{
			return false;
		}
	}

	// ---- 1. UPLOAD ヒープに一時的なバッファを作り、CPU からデータを書く ----
	D3D12_HEAP_PROPERTIES uploadHeap{};
	uploadHeap.Type = D3D12_HEAP_TYPE_UPLOAD;
	D3D12_RESOURCE_DESC uploadDesc{};
	uploadDesc.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
	uploadDesc.Width = uploadSize;
	uploadDesc.Height = 1;
	uploadDesc.DepthOrArraySize = 1;
	uploadDesc.MipLevels = 1;
	uploadDesc.SampleDesc.Count = 1;
	uploadDesc.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
	ComPtr<ID3D12Resource> upload;
	if (FAILED(m_Device->CreateCommittedResource(&uploadHeap, D3D12_HEAP_FLAG_NONE, &uploadDesc,
		D3D12_RESOURCE_STATE_GENERIC_READ, nullptr, IID_PPV_ARGS(&upload))))
	{
		return false;
	}
	uint8_t* mapped = nullptr;
	D3D12_RANGE noRead{ 0, 0 };
	if (FAILED(upload->Map(0, &noRead, reinterpret_cast<void**>(&mapped))))
	{
		return false;
	}
	if (isTexture)
	{
		const uint8_t* source = static_cast<const uint8_t*>(data);
		for (UINT i = 0; i < subresourceCount; ++i)
		{
			const D3D12_PLACED_SUBRESOURCE_FOOTPRINT& footprint = footprints[i];
			for (UINT row = 0; row < rowCounts[i]; ++row)
			{
				std::memcpy(mapped + footprint.Offset + row * footprint.Footprint.RowPitch,
					source + row * rowBytes[i], static_cast<size_t>(rowBytes[i]));
			}
			// data の中では、次のミップは今のミップのすぐ後ろにある
			source += static_cast<size_t>(rowBytes[i]) * rowCounts[i];
		}
	}
	else
	{
		std::memcpy(mapped, data, byteSize);
	}
	upload->Unmap(0, nullptr);

	// ---- 2. コピーの命令を記録して GPU に送る ----
	ComPtr<ID3D12CommandAllocator> allocator;
	ComPtr<ID3D12GraphicsCommandList> list;
	if (FAILED(m_Device->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT, IID_PPV_ARGS(&allocator))) ||
		FAILED(m_Device->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_DIRECT, allocator.Get(), nullptr, IID_PPV_ARGS(&list))))
	{
		return false;
	}
	if (isTexture)
	{
		for (UINT i = 0; i < subresourceCount; ++i)
		{
			D3D12_TEXTURE_COPY_LOCATION dst{};
			dst.pResource = destination;
			dst.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
			dst.SubresourceIndex = i;
			D3D12_TEXTURE_COPY_LOCATION src{};
			src.pResource = upload.Get();
			src.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
			src.PlacedFootprint = footprints[i];
			list->CopyTextureRegion(&dst, 0, 0, 0, &src, nullptr);
		}

		// コピー先(COPY_DEST)からシェーダーで読む使い方へ
		D3D12_RESOURCE_BARRIER barrier{};
		barrier.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
		barrier.Transition.pResource = destination;
		barrier.Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
		barrier.Transition.StateBefore = D3D12_RESOURCE_STATE_COPY_DEST;
		barrier.Transition.StateAfter = finalState;
		list->ResourceBarrier(1, &barrier);
	}
	else
	{
		list->CopyBufferRegion(destination, 0, upload.Get(), 0, byteSize);
	}
	list->Close();
	ID3D12CommandList* lists[] = { list.Get() };
	m_CommandQueue->ExecuteCommandLists(1, lists);

	// ---- 3. コピーが終わるまで待つ(終わる前に upload を消すと壊れる) ----
	WaitForGpu();
	return true;
}
