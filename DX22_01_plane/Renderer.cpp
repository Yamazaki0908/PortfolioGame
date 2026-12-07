#include "Renderer.h"
#include "Application.h"

#include <algorithm>
#include <cfloat>
#include <cstdio>

using Microsoft::WRL::ComPtr;
using namespace DirectX::SimpleMath;

// =============================================================================
// static メンバー
// =============================================================================
ComPtr<IDXGIFactory6> Renderer::m_Factory;
ComPtr<ID3D12Device> Renderer::m_Device;
ComPtr<ID3D12CommandQueue> Renderer::m_CommandQueue;
ComPtr<IDXGISwapChain3> Renderer::m_SwapChain;
ComPtr<ID3D12Resource> Renderer::m_BackBuffers[kFrameCount];
ComPtr<ID3D12Resource> Renderer::m_DepthBuffer;
Texture Renderer::m_DepthTexture;
bool Renderer::m_DepthReading = false;
ComPtr<ID3D12Resource> Renderer::m_ShadowMap;
D3D12_GPU_DESCRIPTOR_HANDLE Renderer::m_ShadowSrv{};
bool Renderer::m_InShadowPass = false;
UINT Renderer::m_DsvDescriptorSize = 0;
ComPtr<ID3D12DescriptorHeap> Renderer::m_RtvHeap;
ComPtr<ID3D12DescriptorHeap> Renderer::m_DsvHeap;
ComPtr<ID3D12DescriptorHeap> Renderer::m_SrvHeap;
UINT Renderer::m_RtvDescriptorSize = 0;
UINT Renderer::m_SrvDescriptorSize = 0;
UINT Renderer::m_NextSrvIndex = Renderer::kFirstFreeSrvIndex;
D3D12_VIEWPORT Renderer::m_Viewport{};
D3D12_RECT Renderer::m_ScissorRect{};

ComPtr<ID3D12CommandAllocator> Renderer::m_CommandAllocators[kFrameCount];
ComPtr<ID3D12GraphicsCommandList> Renderer::m_CommandList;
ComPtr<ID3D12Fence> Renderer::m_Fence;
UINT64 Renderer::m_FenceValues[kFrameCount]{};
UINT64 Renderer::m_NextFenceValue = 1;
HANDLE Renderer::m_FenceEvent = nullptr;
UINT Renderer::m_FrameIndex = 0;
bool Renderer::m_Recording = false;

ComPtr<ID3D12Resource> Renderer::m_UploadRing;
uint8_t* Renderer::m_UploadRingCpu = nullptr;
D3D12_GPU_VIRTUAL_ADDRESS Renderer::m_UploadRingGpu = 0;
size_t Renderer::m_UploadRingOffset = 0;
bool Renderer::m_UploadRingOverflowReported = false;

ComPtr<ID3D12RootSignature> Renderer::m_RootSignature;
std::unordered_map<Renderer::PipelineKey, ComPtr<ID3D12PipelineState>, Renderer::PipelineKeyHash> Renderer::m_Pipelines;
uint32_t Renderer::m_NextShaderId = 1;
std::shared_ptr<Texture> Renderer::m_WhiteTexture;

const VertexShader* Renderer::m_CurrentVS = nullptr;
const PixelShader* Renderer::m_CurrentPS = nullptr;
int Renderer::m_CurrentBlend = BS_ALPHABLEND;
bool Renderer::m_CurrentDepthWrite = true;
bool Renderer::m_CurrentDepthTest = true;
D3D_PRIMITIVE_TOPOLOGY Renderer::m_CurrentTopology = D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST;
D3D12_GPU_VIRTUAL_ADDRESS Renderer::m_VSConstants[kVSConstantSlots]{};
D3D12_GPU_VIRTUAL_ADDRESS Renderer::m_PSConstants[kPSConstantSlots]{};
D3D12_GPU_DESCRIPTOR_HANDLE Renderer::m_CurrentTexture{};
D3D12_VERTEX_BUFFER_VIEW Renderer::m_CurrentVertexBuffer{};
D3D12_INDEX_BUFFER_VIEW Renderer::m_CurrentIndexBuffer{};
ID3D12PipelineState* Renderer::m_BoundPipeline = nullptr;
D3D_PRIMITIVE_TOPOLOGY Renderer::m_BoundTopology = D3D_PRIMITIVE_TOPOLOGY_UNDEFINED;

// =============================================================================
// 初期化
// =============================================================================
HRESULT Renderer::Init()
{
	HRESULT hr = CreateDevice();
	if (FAILED(hr)) return hr;

	// ---- コマンドキュー: GPU に命令を送る窓口 ----
	D3D12_COMMAND_QUEUE_DESC queueDesc{};
	queueDesc.Type = D3D12_COMMAND_LIST_TYPE_DIRECT; // 描画もコピーもできる種類
	hr = m_Device->CreateCommandQueue(&queueDesc, IID_PPV_ARGS(&m_CommandQueue));
	if (FAILED(hr)) return hr;

	// ---- フェンス: GPU が「ここまで終わった」と書き込む数字。CPU はそれを見て待つ ----
	hr = m_Device->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&m_Fence));
	if (FAILED(hr)) return hr;
	m_FenceEvent = CreateEventW(nullptr, FALSE, FALSE, nullptr);
	if (m_FenceEvent == nullptr) return HRESULT_FROM_WIN32(GetLastError());

	hr = CreateSwapChain();
	if (FAILED(hr)) return hr;

	// ---- ディスクリプタヒープ: ビュー(RTV / DSV / SRV)を並べておく表 ----
	D3D12_DESCRIPTOR_HEAP_DESC rtvHeapDesc{};
	rtvHeapDesc.NumDescriptors = kFrameCount;
	rtvHeapDesc.Type = D3D12_DESCRIPTOR_HEAP_TYPE_RTV;
	hr = m_Device->CreateDescriptorHeap(&rtvHeapDesc, IID_PPV_ARGS(&m_RtvHeap));
	if (FAILED(hr)) return hr;
	m_RtvDescriptorSize = m_Device->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_RTV);

	D3D12_DESCRIPTOR_HEAP_DESC dsvHeapDesc{};
	dsvHeapDesc.NumDescriptors = 2; // 画面の深度と、影の画像
	dsvHeapDesc.Type = D3D12_DESCRIPTOR_HEAP_TYPE_DSV;
	hr = m_Device->CreateDescriptorHeap(&dsvHeapDesc, IID_PPV_ARGS(&m_DsvHeap));
	if (FAILED(hr)) return hr;
	m_DsvDescriptorSize = m_Device->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_DSV);

	// テクスチャ用。SHADER_VISIBLE にすると、シェーダーから直接読める
	D3D12_DESCRIPTOR_HEAP_DESC srvHeapDesc{};
	srvHeapDesc.NumDescriptors = kSrvHeapSize;
	srvHeapDesc.Type = D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV;
	srvHeapDesc.Flags = D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE;
	hr = m_Device->CreateDescriptorHeap(&srvHeapDesc, IID_PPV_ARGS(&m_SrvHeap));
	if (FAILED(hr)) return hr;
	m_SrvDescriptorSize = m_Device->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);

	hr = CreateFrameResources();
	if (FAILED(hr)) return hr;
	hr = CreateShadowMap();
	if (FAILED(hr)) return hr;

	// ---- コマンドアロケーター(フレームごと)とコマンドリスト ----
	// アロケーターは命令をためるメモリ。GPU が使い終わるまで再利用できないので、フレームの数だけ持つ
	for (UINT i = 0; i < kFrameCount; ++i)
	{
		hr = m_Device->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT, IID_PPV_ARGS(&m_CommandAllocators[i]));
		if (FAILED(hr)) return hr;
	}
	hr = m_Device->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_DIRECT, m_CommandAllocators[0].Get(), nullptr,
		IID_PPV_ARGS(&m_CommandList));
	if (FAILED(hr)) return hr;
	m_CommandList->Close(); // 作った直後は「記録中」なので、いったん閉じておく

	hr = CreateRootSignature();
	if (FAILED(hr)) return hr;
	hr = CreateUploadRing();
	if (FAILED(hr)) return hr;

	// テクスチャのない描画で読む、白い 1x1 の画像
	const uint32_t white = 0xFFFFFFFF;
	if (!CreateTextureRGBA8(1, 1, &white, false, m_WhiteTexture))
	{
		return E_FAIL;
	}

	RECT client{};
	GetClientRect(Application::GetWindow(), &client);
	UpdateViewport(client.right - client.left, client.bottom - client.top);
	ReportDebugMessages();
	return S_OK;
}

HRESULT Renderer::CreateDevice()
{
#if defined(DEBUG) || defined(_DEBUG)
	// デバッグレイヤー: 使い方の間違いを「出力」ウィンドウに教えてくれる(Debug ビルドだけ)
	ComPtr<ID3D12Debug> debug;
	if (SUCCEEDED(D3D12GetDebugInterface(IID_PPV_ARGS(&debug))))
	{
		debug->EnableDebugLayer();
		std::puts("D3D12 debug layer: on");
	}
	else
	{
		std::puts("D3D12 debug layer: not available (install Graphics Tools to use it)");
	}
	const UINT factoryFlags = DXGI_CREATE_FACTORY_DEBUG;
#else
	const UINT factoryFlags = 0;
#endif
	HRESULT hr = CreateDXGIFactory2(factoryFlags, IID_PPV_ARGS(&m_Factory));
	if (FAILED(hr))
	{
		hr = CreateDXGIFactory2(0, IID_PPV_ARGS(&m_Factory)); // デバッグ用の DXGI がない PC 向け
		if (FAILED(hr)) return hr;
	}

	// ノート PC では内蔵 GPU と専用 GPU があるので、性能の高い方から順に試す
	ComPtr<IDXGIAdapter1> adapter;
	for (UINT i = 0; m_Factory->EnumAdapterByGpuPreference(i, DXGI_GPU_PREFERENCE_HIGH_PERFORMANCE,
		IID_PPV_ARGS(&adapter)) != DXGI_ERROR_NOT_FOUND; ++i)
	{
		DXGI_ADAPTER_DESC1 desc{};
		adapter->GetDesc1(&desc);
		if ((desc.Flags & DXGI_ADAPTER_FLAG_SOFTWARE) != 0)
		{
			continue;
		}
		if (SUCCEEDED(D3D12CreateDevice(adapter.Get(), D3D_FEATURE_LEVEL_11_0, IID_PPV_ARGS(&m_Device))))
		{
			char name[256]{};
			WideCharToMultiByte(CP_UTF8, 0, desc.Description, -1, name, sizeof(name), nullptr, nullptr);
			OutputDebugStringA((std::string("D3D12 adapter: ") + name + "\n").c_str());
			return S_OK;
		}
	}
	return D3D12CreateDevice(nullptr, D3D_FEATURE_LEVEL_11_0, IID_PPV_ARGS(&m_Device));
}

HRESULT Renderer::CreateSwapChain()
{
	HWND window = Application::GetWindow();
	RECT client{};
	GetClientRect(window, &client);

	// スワップチェーン: 画面に出す画像を kFrameCount 枚持ち、描き終えたものと入れ替えて表示する
	DXGI_SWAP_CHAIN_DESC1 desc{};
	desc.Width = static_cast<UINT>((std::max)(1L, client.right - client.left));
	desc.Height = static_cast<UINT>((std::max)(1L, client.bottom - client.top));
	desc.Format = kBackBufferFormat;
	desc.SampleDesc.Count = 1;
	desc.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
	desc.BufferCount = kFrameCount;
	desc.SwapEffect = DXGI_SWAP_EFFECT_FLIP_DISCARD; // DirectX 12 で使える、今の表示方式
	desc.Scaling = DXGI_SCALING_STRETCH;

	ComPtr<IDXGISwapChain1> swapChain;
	HRESULT hr = m_Factory->CreateSwapChainForHwnd(m_CommandQueue.Get(), window, &desc, nullptr, nullptr, &swapChain);
	if (FAILED(hr)) return hr;
	// Alt+Enter の全画面切り替えは使わない(F11 で自前のフルスクリーンにする)
	m_Factory->MakeWindowAssociation(window, DXGI_MWA_NO_ALT_ENTER);
	hr = swapChain.As(&m_SwapChain);
	if (FAILED(hr)) return hr;
	m_FrameIndex = m_SwapChain->GetCurrentBackBufferIndex();
	return S_OK;
}

// バックバッファの RTV(描き込むためのビュー)と、同じ大きさの深度バッファを作る
HRESULT Renderer::CreateFrameResources()
{
	D3D12_CPU_DESCRIPTOR_HANDLE rtv = m_RtvHeap->GetCPUDescriptorHandleForHeapStart();
	for (UINT i = 0; i < kFrameCount; ++i)
	{
		HRESULT hr = m_SwapChain->GetBuffer(i, IID_PPV_ARGS(&m_BackBuffers[i]));
		if (FAILED(hr)) return hr;
		m_Device->CreateRenderTargetView(m_BackBuffers[i].Get(), nullptr, rtv);
		rtv.ptr += m_RtvDescriptorSize;
	}

	const D3D12_RESOURCE_DESC backDesc = m_BackBuffers[0]->GetDesc();

	D3D12_HEAP_PROPERTIES heap{};
	heap.Type = D3D12_HEAP_TYPE_DEFAULT;
	D3D12_RESOURCE_DESC depthDesc{};
	depthDesc.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
	depthDesc.Width = backDesc.Width;
	depthDesc.Height = backDesc.Height;
	depthDesc.DepthOrArraySize = 1;
	depthDesc.MipLevels = 1;
	depthDesc.Format = kDepthResourceFormat; // 型なし: DSV(書く)と SRV(読む)で見方を変える
	depthDesc.SampleDesc.Count = 1;
	depthDesc.Flags = D3D12_RESOURCE_FLAG_ALLOW_DEPTH_STENCIL;
	D3D12_CLEAR_VALUE clear{};
	clear.Format = kDepthFormat;
	clear.DepthStencil.Depth = 1.0f;
	HRESULT hr = m_Device->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &depthDesc,
		D3D12_RESOURCE_STATE_DEPTH_WRITE, &clear, IID_PPV_ARGS(&m_DepthBuffer));
	if (FAILED(hr)) return hr;

	D3D12_DEPTH_STENCIL_VIEW_DESC dsvDesc{};
	dsvDesc.Format = kDepthFormat;
	dsvDesc.ViewDimension = D3D12_DSV_DIMENSION_TEXTURE2D;
	m_Device->CreateDepthStencilView(m_DepthBuffer.Get(), &dsvDesc, GetDsv(kMainDsvIndex));

	// 同じ深度バッファを、シェーダーから読むための SRV(場所はいつも kDepthSrvIndex)
	D3D12_SHADER_RESOURCE_VIEW_DESC srvDesc{};
	srvDesc.Format = kDepthSrvFormat;
	srvDesc.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
	srvDesc.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
	srvDesc.Texture2D.MipLevels = 1;
	D3D12_CPU_DESCRIPTOR_HANDLE srvCpu = m_SrvHeap->GetCPUDescriptorHandleForHeapStart();
	srvCpu.ptr += static_cast<SIZE_T>(kDepthSrvIndex) * m_SrvDescriptorSize;
	m_Device->CreateShaderResourceView(m_DepthBuffer.Get(), &srvDesc, srvCpu);
	m_DepthTexture.resource = m_DepthBuffer;
	m_DepthTexture.gpuHandle = m_SrvHeap->GetGPUDescriptorHandleForHeapStart();
	m_DepthTexture.gpuHandle.ptr += static_cast<UINT64>(kDepthSrvIndex) * m_SrvDescriptorSize;
	m_DepthTexture.width = static_cast<unsigned int>(backDesc.Width);
	m_DepthTexture.height = backDesc.Height;
	m_DepthReading = false;
	return S_OK;
}

// =============================================================================
// 影の画像(シャドウマップ)
//
// 画面の深度バッファと同じく 32bit の型なしで作り、描くとき(DSV)は D32_FLOAT、
// 読むとき(SRV)は R32_FLOAT として見る。最初は「読む用」にしておく
// (影を 1 回も描いていないフレームでも、シェーダーに渡せるように)。
// =============================================================================
HRESULT Renderer::CreateShadowMap()
{
	D3D12_HEAP_PROPERTIES heap{};
	heap.Type = D3D12_HEAP_TYPE_DEFAULT;
	D3D12_RESOURCE_DESC desc{};
	desc.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
	desc.Width = kShadowMapSize;
	desc.Height = kShadowMapSize;
	desc.DepthOrArraySize = 1;
	desc.MipLevels = 1;
	desc.Format = kDepthResourceFormat;
	desc.SampleDesc.Count = 1;
	desc.Flags = D3D12_RESOURCE_FLAG_ALLOW_DEPTH_STENCIL;
	D3D12_CLEAR_VALUE clear{};
	clear.Format = kDepthFormat;
	clear.DepthStencil.Depth = 1.0f;
	HRESULT hr = m_Device->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &desc,
		D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE, &clear, IID_PPV_ARGS(&m_ShadowMap));
	if (FAILED(hr)) return hr;

	D3D12_DEPTH_STENCIL_VIEW_DESC dsvDesc{};
	dsvDesc.Format = kDepthFormat;
	dsvDesc.ViewDimension = D3D12_DSV_DIMENSION_TEXTURE2D;
	m_Device->CreateDepthStencilView(m_ShadowMap.Get(), &dsvDesc, GetDsv(kShadowDsvIndex));

	D3D12_SHADER_RESOURCE_VIEW_DESC srvDesc{};
	srvDesc.Format = kDepthSrvFormat;
	srvDesc.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
	srvDesc.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
	srvDesc.Texture2D.MipLevels = 1;
	D3D12_CPU_DESCRIPTOR_HANDLE srvCpu = m_SrvHeap->GetCPUDescriptorHandleForHeapStart();
	srvCpu.ptr += static_cast<SIZE_T>(kShadowSrvIndex) * m_SrvDescriptorSize;
	m_Device->CreateShaderResourceView(m_ShadowMap.Get(), &srvDesc, srvCpu);
	m_ShadowSrv = m_SrvHeap->GetGPUDescriptorHandleForHeapStart();
	m_ShadowSrv.ptr += static_cast<UINT64>(kShadowSrvIndex) * m_SrvDescriptorSize;
	return S_OK;
}

D3D12_CPU_DESCRIPTOR_HANDLE Renderer::GetMainRtv()
{
	D3D12_CPU_DESCRIPTOR_HANDLE rtv = m_RtvHeap->GetCPUDescriptorHandleForHeapStart();
	rtv.ptr += static_cast<SIZE_T>(m_FrameIndex) * m_RtvDescriptorSize;
	return rtv;
}

D3D12_CPU_DESCRIPTOR_HANDLE Renderer::GetDsv(UINT index)
{
	D3D12_CPU_DESCRIPTOR_HANDLE dsv = m_DsvHeap->GetCPUDescriptorHandleForHeapStart();
	dsv.ptr += static_cast<SIZE_T>(index) * m_DsvDescriptorSize;
	return dsv;
}

void Renderer::ReleaseFrameResources()
{
	for (UINT i = 0; i < kFrameCount; ++i)
	{
		m_BackBuffers[i].Reset();
	}
	m_DepthTexture.resource.Reset();
	m_DepthBuffer.Reset();
}

// =============================================================================
// ルートシグネチャ: シェーダーに渡すものの一覧表
//
//   頂点シェーダー:   b0 ワールド、b1 ビュー、b2 プロジェクション、b3 骨の行列
//   ピクセルシェーダー: b0 ライト、b1 効果ごとの設定、t0 テクスチャ、t1 影の画像、
//                     s0 サンプラー(固定)、s1 影を比べるサンプラー(固定)
//
// 定数バッファは「ルート CBV」にした。ヒープを使わずアドレスを直接渡せるので、
// 毎フレーム書き換える小さなデータ(行列・ライト)を一番簡単に渡せる。
// =============================================================================
HRESULT Renderer::CreateRootSignature()
{
	D3D12_ROOT_PARAMETER parameters[RootParameterCount]{};
	for (UINT i = 0; i < kVSConstantSlots; ++i)
	{
		parameters[RootVS_B0 + i].ParameterType = D3D12_ROOT_PARAMETER_TYPE_CBV;
		parameters[RootVS_B0 + i].Descriptor.ShaderRegister = i;
		parameters[RootVS_B0 + i].ShaderVisibility = D3D12_SHADER_VISIBILITY_VERTEX;
	}
	parameters[RootPS_B0].ParameterType = D3D12_ROOT_PARAMETER_TYPE_CBV;
	parameters[RootPS_B0].Descriptor.ShaderRegister = 0;
	parameters[RootPS_B0].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;

	// テクスチャは SRV なので、ディスクリプタヒープの中の場所(テーブル)で渡す
	D3D12_DESCRIPTOR_RANGE range{};
	range.RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_SRV;
	range.NumDescriptors = 1;
	range.BaseShaderRegister = 0;
	range.OffsetInDescriptorsFromTableStart = 0;
	parameters[RootPS_T0].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
	parameters[RootPS_T0].DescriptorTable.NumDescriptorRanges = 1;
	parameters[RootPS_T0].DescriptorTable.pDescriptorRanges = &range;
	parameters[RootPS_T0].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;

	// 効果ごとの設定(光の筋の歩数・空気の濃さなど)。ライト(b0)とは別に渡す
	parameters[RootPS_B1].ParameterType = D3D12_ROOT_PARAMETER_TYPE_CBV;
	parameters[RootPS_B1].Descriptor.ShaderRegister = 1;
	parameters[RootPS_B1].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;

	// 影の画像(t1)。テクスチャ(t0)はオブジェクトごとに変わるが、影の画像はいつも同じなので別の表にする
	D3D12_DESCRIPTOR_RANGE shadowRange{};
	shadowRange.RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_SRV;
	shadowRange.NumDescriptors = 1;
	shadowRange.BaseShaderRegister = 1;
	shadowRange.OffsetInDescriptorsFromTableStart = 0;
	parameters[RootPS_T1].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
	parameters[RootPS_T1].DescriptorTable.NumDescriptorRanges = 1;
	parameters[RootPS_T1].DescriptorTable.pDescriptorRanges = &shadowRange;
	parameters[RootPS_T1].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;

	// サンプラーは変えないので、ルートシグネチャに固定で埋め込む(DirectX 11 のときと同じ設定)
	D3D12_STATIC_SAMPLER_DESC sampler{};
	sampler.Filter = D3D12_FILTER_ANISOTROPIC;
	sampler.AddressU = D3D12_TEXTURE_ADDRESS_MODE_WRAP;
	sampler.AddressV = D3D12_TEXTURE_ADDRESS_MODE_WRAP;
	sampler.AddressW = D3D12_TEXTURE_ADDRESS_MODE_WRAP;
	sampler.MaxAnisotropy = 4;
	sampler.ComparisonFunc = D3D12_COMPARISON_FUNC_NEVER;
	sampler.BorderColor = D3D12_STATIC_BORDER_COLOR_OPAQUE_WHITE;
	sampler.MaxLOD = D3D12_FLOAT32_MAX;
	sampler.ShaderRegister = 0;
	sampler.ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;

	// 影を調べるサンプラー(s1)。「影の画像の深度 >= この点の深度なら 1(光が届く)」を
	// 周りの 2x2 ピクセルで比べて混ぜてくれる(影のふちが少しなめらかになる)。
	// 画像の外は白(深度 1 = いちばん奥)にして、影なしにする
	D3D12_STATIC_SAMPLER_DESC shadowSampler{};
	shadowSampler.Filter = D3D12_FILTER_COMPARISON_MIN_MAG_LINEAR_MIP_POINT;
	shadowSampler.AddressU = D3D12_TEXTURE_ADDRESS_MODE_BORDER;
	shadowSampler.AddressV = D3D12_TEXTURE_ADDRESS_MODE_BORDER;
	shadowSampler.AddressW = D3D12_TEXTURE_ADDRESS_MODE_BORDER;
	shadowSampler.ComparisonFunc = D3D12_COMPARISON_FUNC_LESS_EQUAL;
	shadowSampler.BorderColor = D3D12_STATIC_BORDER_COLOR_OPAQUE_WHITE;
	shadowSampler.MaxLOD = D3D12_FLOAT32_MAX;
	shadowSampler.ShaderRegister = 1;
	shadowSampler.ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
	const D3D12_STATIC_SAMPLER_DESC samplers[] = { sampler, shadowSampler };

	D3D12_ROOT_SIGNATURE_DESC desc{};
	desc.NumParameters = RootParameterCount;
	desc.pParameters = parameters;
	desc.NumStaticSamplers = 2;
	desc.pStaticSamplers = samplers;
	desc.Flags = D3D12_ROOT_SIGNATURE_FLAG_ALLOW_INPUT_ASSEMBLER_INPUT_LAYOUT;

	ComPtr<ID3DBlob> blob;
	ComPtr<ID3DBlob> error;
	HRESULT hr = D3D12SerializeRootSignature(&desc, D3D_ROOT_SIGNATURE_VERSION_1, &blob, &error);
	if (FAILED(hr))
	{
		if (error) OutputDebugStringA(static_cast<const char*>(error->GetBufferPointer()));
		return hr;
	}
	return m_Device->CreateRootSignature(0, blob->GetBufferPointer(), blob->GetBufferSize(),
		IID_PPV_ARGS(&m_RootSignature));
}

// =============================================================================
// 終了
// =============================================================================
void Renderer::Uninit()
{
	if (m_Device == nullptr)
	{
		return;
	}
	WaitForGpu(); // GPU がまだ使っているものを消さないように、全部終わるまで待つ

	m_Pipelines.clear();
	m_WhiteTexture.reset();
	m_ShadowMap.Reset();
	if (m_UploadRing)
	{
		m_UploadRing->Unmap(0, nullptr);
		m_UploadRingCpu = nullptr;
		m_UploadRing.Reset();
	}
	m_RootSignature.Reset();
	m_CommandList.Reset();
	for (UINT i = 0; i < kFrameCount; ++i)
	{
		m_CommandAllocators[i].Reset();
	}
	ReleaseFrameResources();
	m_SrvHeap.Reset();
	m_DsvHeap.Reset();
	m_RtvHeap.Reset();
	m_SwapChain.Reset();
	m_Fence.Reset();
	if (m_FenceEvent != nullptr)
	{
		CloseHandle(m_FenceEvent);
		m_FenceEvent = nullptr;
	}
	m_CommandQueue.Reset();
	m_Device.Reset();
	m_Factory.Reset();
}

// GPU に「ここまで終わったらこの数字を書いて」と頼み(Signal)、その数字になるまで待つ
void Renderer::WaitForGpu()
{
	if (m_CommandQueue == nullptr || m_Fence == nullptr)
	{
		return;
	}
	const UINT64 value = m_NextFenceValue++;
	if (FAILED(m_CommandQueue->Signal(m_Fence.Get(), value)))
	{
		return;
	}
	if (m_Fence->GetCompletedValue() < value)
	{
		m_Fence->SetEventOnCompletion(value, m_FenceEvent);
		WaitForSingleObject(m_FenceEvent, INFINITE);
	}
}

// =============================================================================
// ウィンドウの大きさが変わったとき
// =============================================================================
HRESULT Renderer::ResizeWindow(int width, int height)
{
	if (!m_SwapChain) return S_FALSE;
	// サイズ 0 ではバッファを作れず、縦横比の計算も 0 除算になる
	if (width <= 0 || height <= 0) return S_FALSE;

	// バックバッファを作り直す前に、GPU がそれを使い終わるのを待つ
	WaitForGpu();
	ReleaseFrameResources();

	HRESULT resizeResult = m_SwapChain->ResizeBuffers(kFrameCount, width, height, kBackBufferFormat, 0);
	// 失敗しても描画先を失わないよう、ビューは必ず作り直す
	HRESULT hr = CreateFrameResources();
	if (FAILED(hr)) return hr;
	m_FrameIndex = m_SwapChain->GetCurrentBackBufferIndex();
	if (FAILED(resizeResult))
	{
		OutputDebugStringA("ResizeBuffers failed\n");
		return resizeResult;
	}

	UpdateViewport(width, height);
	return S_OK;
}

// ウィンドウとゲーム画面の縦横比を比べて、余った所を黒帯にする
void Renderer::UpdateViewport(int width, int height)
{
	if (width <= 0 || height <= 0) return;
	const float windowAspect = static_cast<float>(width) / static_cast<float>(height);
	const float targetAspect = static_cast<float>(Application::GetWidth()) / static_cast<float>(Application::GetHeight());

	D3D12_VIEWPORT viewport{};
	if (windowAspect > targetAspect)
	{
		// ウィンドウが横長: 高さに合わせて幅を決める
		viewport.Height = static_cast<float>(height);
		viewport.Width = height * targetAspect;
		viewport.TopLeftX = (width - viewport.Width) / 2.0f;
	}
	else
	{
		// ウィンドウが縦長: 幅に合わせて高さを決める
		viewport.Width = static_cast<float>(width);
		viewport.Height = width / targetAspect;
		viewport.TopLeftY = (height - viewport.Height) / 2.0f;
	}
	viewport.MinDepth = 0.0f;
	viewport.MaxDepth = 1.0f;
	m_Viewport = viewport;

	// シザー矩形(この外には描かない)。DirectX 12 では必ず設定する
	m_ScissorRect.left = static_cast<LONG>(viewport.TopLeftX);
	m_ScissorRect.top = static_cast<LONG>(viewport.TopLeftY);
	m_ScissorRect.right = static_cast<LONG>(viewport.TopLeftX + viewport.Width);
	m_ScissorRect.bottom = static_cast<LONG>(viewport.TopLeftY + viewport.Height);
}

// =============================================================================
// デバッグレイヤーのメッセージ(Debug ビルドだけ)
// DirectX 12 は間違った使い方をしても、すぐには落ちずに画面が乱れるだけのことが多い。
// デバッグレイヤーが見つけた問題を毎フレーム取り出して表示し、気づけるようにする。
// =============================================================================
void Renderer::ReportDebugMessages()
{
#if defined(DEBUG) || defined(_DEBUG)
	ComPtr<ID3D12InfoQueue> queue;
	if (m_Device == nullptr || FAILED(m_Device.As(&queue)))
	{
		return;
	}
	const UINT64 count = queue->GetNumStoredMessages();
	for (UINT64 i = 0; i < count; ++i)
	{
		SIZE_T length = 0;
		queue->GetMessage(i, nullptr, &length);
		std::vector<uint8_t> buffer(length);
		D3D12_MESSAGE* message = reinterpret_cast<D3D12_MESSAGE*>(buffer.data());
		if (FAILED(queue->GetMessage(i, message, &length)))
		{
			continue;
		}
		if (message->Severity > D3D12_MESSAGE_SEVERITY_WARNING)
		{
			continue; // INFO と MESSAGE は出さない
		}
		const char* level = message->Severity == D3D12_MESSAGE_SEVERITY_WARNING ? "WARNING" : "ERROR";
		const std::string line = std::string("D3D12 ") + level + ": " + message->pDescription + "\n";
		OutputDebugStringA(line.c_str());
		std::fputs(line.c_str(), stdout);
	}
	if (count > 0)
	{
		std::fflush(stdout);
	}
	queue->ClearStoredMessages();
#endif
}

// =============================================================================
// SRV の置き場所
// =============================================================================
UINT Renderer::AllocateSrvIndex()
{
	if (m_NextSrvIndex >= kSrvHeapSize)
	{
		OutputDebugStringA("SRV heap is full\n");
		return kSrvHeapSize - 1;
	}
	return m_NextSrvIndex++;
}

D3D12_CPU_DESCRIPTOR_HANDLE Renderer::GetImGuiFontCpuHandle()
{
	D3D12_CPU_DESCRIPTOR_HANDLE handle = m_SrvHeap->GetCPUDescriptorHandleForHeapStart();
	handle.ptr += static_cast<SIZE_T>(kImGuiFontSrvIndex) * m_SrvDescriptorSize;
	return handle;
}

D3D12_GPU_DESCRIPTOR_HANDLE Renderer::GetImGuiFontGpuHandle()
{
	D3D12_GPU_DESCRIPTOR_HANDLE handle = m_SrvHeap->GetGPUDescriptorHandleForHeapStart();
	handle.ptr += static_cast<UINT64>(kImGuiFontSrvIndex) * m_SrvDescriptorSize;
	return handle;
}
