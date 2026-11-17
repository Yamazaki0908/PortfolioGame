#include "Renderer.h"
#include "Application.h"

using Microsoft::WRL::ComPtr;
using namespace DirectX::SimpleMath;

// =============================================================================
// 1 フレームの始まりと終わり
//
//   DrawStart: このバックバッファの前回の命令を GPU が終えるまで待つ
//              → 命令の記録を始める → 「表示用」から「描き込み用」へ(バリア) → 画面を塗りつぶす
//   (各オブジェクトが Draw を呼んで、命令がコマンドリストにたまる)
//   DrawEnd:   「描き込み用」から「表示用」へ(バリア) → 記録を終えて GPU に送る → 表示
//              → 「このフレームの命令が終わったらこの数字」をフェンスに頼んでおく
// =============================================================================
void Renderer::DrawStart()
{
	if (!m_SwapChain || !m_BackBuffers[0])
	{
		return;
	}

	// ---- 1. 待つ: このバックバッファを使った前回のフレームを GPU が終えるまで ----
	m_FrameIndex = m_SwapChain->GetCurrentBackBufferIndex();
	const UINT64 waitValue = m_FenceValues[m_FrameIndex];
	if (m_Fence->GetCompletedValue() < waitValue)
	{
		m_Fence->SetEventOnCompletion(waitValue, m_FenceEvent);
		WaitForSingleObject(m_FenceEvent, INFINITE);
	}

	// ---- 2. 記録を始める(アロケーターは GPU が使い終わったので空にして再利用できる) ----
	m_CommandAllocators[m_FrameIndex]->Reset();
	m_CommandList->Reset(m_CommandAllocators[m_FrameIndex].Get(), nullptr);
	m_Recording = true;
	m_UploadRingOffset = static_cast<size_t>(m_FrameIndex) * kUploadRingSize; // このフレームの一時データ置き場

	// ---- 3. バックバッファを「描き込み用」にする ----
	Transition(m_BackBuffers[m_FrameIndex].Get(), D3D12_RESOURCE_STATE_PRESENT, D3D12_RESOURCE_STATE_RENDER_TARGET);

	D3D12_CPU_DESCRIPTOR_HANDLE rtv = m_RtvHeap->GetCPUDescriptorHandleForHeapStart();
	rtv.ptr += static_cast<SIZE_T>(m_FrameIndex) * m_RtvDescriptorSize;
	const D3D12_CPU_DESCRIPTOR_HANDLE dsv = m_DsvHeap->GetCPUDescriptorHandleForHeapStart();
	m_CommandList->OMSetRenderTargets(1, &rtv, FALSE, &dsv);

	// ---- 4. 塗りつぶす(ウィンドウ全体。縦横比が違うときの黒帯もここで黒になる) ----
	const float clearColor[4] = { 0.015f, 0.02f, 0.035f, 1.0f };
	m_CommandList->ClearRenderTargetView(rtv, clearColor, 0, nullptr);
	m_CommandList->ClearDepthStencilView(dsv, D3D12_CLEAR_FLAG_DEPTH, 1.0f, 0, 0, nullptr);

	m_CommandList->RSSetViewports(1, &m_Viewport);
	m_CommandList->RSSetScissorRects(1, &m_ScissorRect);

	// ---- 5. このフレームで使う表と一覧表 ----
	ID3D12DescriptorHeap* heaps[] = { m_SrvHeap.Get() };
	m_CommandList->SetDescriptorHeaps(1, heaps);
	m_CommandList->SetGraphicsRootSignature(m_RootSignature.Get());

	// 前のフレームの状態は持ち越さない(一時データの置き場所が変わるため)
	m_BoundPipeline = nullptr;
	m_BoundTopology = D3D_PRIMITIVE_TOPOLOGY_UNDEFINED;
	m_CurrentTexture = m_WhiteTexture->gpuHandle;
	for (UINT i = 0; i < kVSConstantSlots; ++i)
	{
		m_VSConstants[i] = 0;
	}
	m_PSConstants = 0;
	// 行列は、まだ何も設定されていないときのために単位行列にしておく
	Matrix identity = Matrix::Identity;
	SetWorldMatrix(&identity);
	SetViewMatrix(&identity);
	SetProjectionMatrix(&identity);
}

void Renderer::DrawEnd()
{
	if (!m_Recording)
	{
		return;
	}

	// ---- 1. バックバッファを「表示用」に戻して、記録を終える ----
	Transition(m_BackBuffers[m_FrameIndex].Get(), D3D12_RESOURCE_STATE_RENDER_TARGET, D3D12_RESOURCE_STATE_PRESENT);
	m_CommandList->Close();
	m_Recording = false;

	// ---- 2. GPU に送って、表示する(1 = 画面の更新に合わせる) ----
	ID3D12CommandList* lists[] = { m_CommandList.Get() };
	m_CommandQueue->ExecuteCommandLists(1, lists);
	m_SwapChain->Present(1, 0);

	// ---- 3. 「ここまで終わったらこの数字」をフェンスに頼む。次にこのバックバッファを使う前に待つ ----
	const UINT64 value = m_NextFenceValue++;
	m_CommandQueue->Signal(m_Fence.Get(), value);
	m_FenceValues[m_FrameIndex] = value;

	ReportDebugMessages();
}

// リソースの使い方が変わることを GPU に伝える(例: 表示用 → 描き込み用)。
// 伝えないと、GPU がまだ前の使い方で読み書きしている途中に次の処理が始まることがある。
void Renderer::Transition(ID3D12Resource* resource, D3D12_RESOURCE_STATES before, D3D12_RESOURCE_STATES after)
{
	D3D12_RESOURCE_BARRIER barrier{};
	barrier.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
	barrier.Transition.pResource = resource;
	barrier.Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
	barrier.Transition.StateBefore = before;
	barrier.Transition.StateAfter = after;
	m_CommandList->ResourceBarrier(1, &barrier);
}

// =============================================================================
// 状態の設定(ここでは覚えるだけ。GPU に伝えるのは Draw のとき)
// =============================================================================
void Renderer::SetDepthEnable(bool enable)
{
	// DirectX 11 のときと同じく、false でも深度の判定はして、書き込みだけしない
	m_CurrentDepthWrite = enable;
}

void Renderer::SetATCEnable(bool enable)
{
	(void)enable;
	m_CurrentBlend = BS_NONE;
}

void Renderer::SetBlendState(int blendState)
{
	if (blendState >= 0 && blendState < MAX_BLENDSTATE)
	{
		m_CurrentBlend = blendState;
	}
}

void Renderer::SetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY topology)
{
	m_CurrentTopology = topology;
}

void Renderer::SetShaders(const VertexShader* vertexShader, const PixelShader* pixelShader)
{
	m_CurrentVS = vertexShader;
	m_CurrentPS = pixelShader;
}

void Renderer::SetPixelShader(const PixelShader* pixelShader)
{
	m_CurrentPS = pixelShader;
}

void Renderer::SetTexture(const Texture* texture)
{
	m_CurrentTexture = (texture != nullptr && texture->resource) ? texture->gpuHandle : m_WhiteTexture->gpuHandle;
}

void Renderer::SetVertexBuffer(const D3D12_VERTEX_BUFFER_VIEW& view)
{
	m_CurrentVertexBuffer = view;
}

void Renderer::SetIndexBuffer(const D3D12_INDEX_BUFFER_VIEW& view)
{
	m_CurrentIndexBuffer = view;
}

// 定数は「そのフレームの一時データ置き場」にコピーしてアドレスを覚える。
// コピーした中身は GPU がこのフレームを描き終えるまで変わらないので、
// DirectX 11 の UpdateSubresource と同じように、呼んだ時点の値で描かれる。
void Renderer::SetVSConstants(UINT slot, const void* data, UINT size)
{
	if (slot >= kVSConstantSlots || !m_Recording) return;
	m_VSConstants[slot] = UploadTransient(data, size, D3D12_CONSTANT_BUFFER_DATA_PLACEMENT_ALIGNMENT);
}

void Renderer::SetPSConstants(UINT slot, const void* data, UINT size)
{
	if (slot != 0 || !m_Recording) return;
	m_PSConstants = UploadTransient(data, size, D3D12_CONSTANT_BUFFER_DATA_PLACEMENT_ALIGNMENT);
}

// =============================================================================
// 行列(シェーダーの mul の向きに合わせて、転置してから送る)
// =============================================================================
void Renderer::SetWorldViewProjection2D()
{
	Matrix world = Matrix::Identity;
	SetVSConstants(0, &world, sizeof(world));
	Matrix view = Matrix::Identity;
	SetVSConstants(1, &view, sizeof(view));

	// 2D 描画を左上原点にする
	Matrix projection = DirectX::XMMatrixOrthographicOffCenterLH(
		0.0f, static_cast<float>(Application::GetWidth()),
		static_cast<float>(Application::GetHeight()), 0.0f,
		0.0f, 1.0f);
	projection = projection.Transpose();
	SetVSConstants(2, &projection, sizeof(projection));
}

void Renderer::SetWorldMatrix(Matrix* worldMatrix)
{
	Matrix world = worldMatrix->Transpose();
	SetVSConstants(0, &world, sizeof(world));
}

void Renderer::SetViewMatrix(Matrix* viewMatrix)
{
	Matrix view = viewMatrix->Transpose();
	SetVSConstants(1, &view, sizeof(view));
}

void Renderer::SetProjectionMatrix(Matrix* projectionMatrix)
{
	Matrix projection = projectionMatrix->Transpose();
	SetVSConstants(2, &projection, sizeof(projection));
}

// =============================================================================
// パイプラインステート(PSO)
//
// DirectX 11 ではシェーダー・ブレンド・深度などを別々に設定できたが、DirectX 12 では
// それらを 1 つの PSO にまとめて先に作っておく必要がある。作るのは重いので、
// 組み合わせ(PipelineKey)ごとに 1 回だけ作り、あとは表から探して使い回す。
// =============================================================================
namespace
{
	D3D12_PRIMITIVE_TOPOLOGY_TYPE ToTopologyType(D3D_PRIMITIVE_TOPOLOGY topology)
	{
		switch (topology)
		{
		case D3D_PRIMITIVE_TOPOLOGY_POINTLIST:
			return D3D12_PRIMITIVE_TOPOLOGY_TYPE_POINT;
		case D3D_PRIMITIVE_TOPOLOGY_LINELIST:
		case D3D_PRIMITIVE_TOPOLOGY_LINESTRIP:
			return D3D12_PRIMITIVE_TOPOLOGY_TYPE_LINE;
		default:
			return D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
		}
	}

	// DirectX 11 のときのブレンドステート 4 種類と同じ設定
	D3D12_RENDER_TARGET_BLEND_DESC MakeBlend(int blendState)
	{
		D3D12_RENDER_TARGET_BLEND_DESC blend{};
		blend.BlendEnable = blendState != BS_NONE;
		blend.SrcBlend = D3D12_BLEND_SRC_ALPHA;
		blend.DestBlend = D3D12_BLEND_INV_SRC_ALPHA;
		blend.BlendOp = D3D12_BLEND_OP_ADD;
		blend.SrcBlendAlpha = D3D12_BLEND_ONE;
		blend.DestBlendAlpha = D3D12_BLEND_ZERO;
		blend.BlendOpAlpha = D3D12_BLEND_OP_ADD;
		blend.LogicOp = D3D12_LOGIC_OP_NOOP;
		blend.RenderTargetWriteMask = D3D12_COLOR_WRITE_ENABLE_ALL;
		if (blendState == BS_ADDITIVE)
		{
			blend.DestBlend = D3D12_BLEND_ONE;
		}
		else if (blendState == BS_SUBTRACTION)
		{
			blend.DestBlend = D3D12_BLEND_ONE;
			blend.BlendOp = D3D12_BLEND_OP_REV_SUBTRACT;
		}
		return blend;
	}
}

ID3D12PipelineState* Renderer::GetPipelineState()
{
	PipelineKey key;
	key.vertexShader = m_CurrentVS->id;
	key.pixelShader = m_CurrentPS->id;
	key.blend = static_cast<uint8_t>(m_CurrentBlend);
	key.depthWrite = m_CurrentDepthWrite ? 1 : 0;
	key.topologyType = static_cast<uint8_t>(ToTopologyType(m_CurrentTopology));

	auto found = m_Pipelines.find(key);
	if (found != m_Pipelines.end())
	{
		return found->second.Get();
	}

	D3D12_GRAPHICS_PIPELINE_STATE_DESC desc{};
	desc.pRootSignature = m_RootSignature.Get();
	desc.VS = { m_CurrentVS->code.data(), m_CurrentVS->code.size() };
	desc.PS = { m_CurrentPS->code.data(), m_CurrentPS->code.size() };
	desc.InputLayout = { m_CurrentVS->layout.data(), static_cast<UINT>(m_CurrentVS->layout.size()) };
	desc.BlendState.IndependentBlendEnable = FALSE;
	desc.BlendState.RenderTarget[0] = MakeBlend(m_CurrentBlend);
	desc.SampleMask = UINT_MAX;

	// ラスタライザ: 塗りつぶし、裏面は描かない(DirectX 11 のときと同じ)
	desc.RasterizerState.FillMode = D3D12_FILL_MODE_SOLID;
	desc.RasterizerState.CullMode = D3D12_CULL_MODE_BACK;
	desc.RasterizerState.FrontCounterClockwise = FALSE;
	desc.RasterizerState.DepthBias = D3D12_DEFAULT_DEPTH_BIAS;
	desc.RasterizerState.DepthBiasClamp = D3D12_DEFAULT_DEPTH_BIAS_CLAMP;
	desc.RasterizerState.SlopeScaledDepthBias = D3D12_DEFAULT_SLOPE_SCALED_DEPTH_BIAS;
	desc.RasterizerState.DepthClipEnable = TRUE;

	// 深度: 手前のものだけ描く。書き込むかどうかは SetDepthEnable で決める
	desc.DepthStencilState.DepthEnable = TRUE;
	desc.DepthStencilState.DepthWriteMask = m_CurrentDepthWrite ? D3D12_DEPTH_WRITE_MASK_ALL : D3D12_DEPTH_WRITE_MASK_ZERO;
	desc.DepthStencilState.DepthFunc = D3D12_COMPARISON_FUNC_LESS_EQUAL;
	desc.DepthStencilState.StencilEnable = FALSE;

	desc.PrimitiveTopologyType = ToTopologyType(m_CurrentTopology);
	desc.NumRenderTargets = 1;
	desc.RTVFormats[0] = kBackBufferFormat;
	desc.DSVFormat = kDepthFormat;
	desc.SampleDesc.Count = 1;

	ComPtr<ID3D12PipelineState> pipeline;
	if (FAILED(m_Device->CreateGraphicsPipelineState(&desc, IID_PPV_ARGS(&pipeline))))
	{
		OutputDebugStringA("CreateGraphicsPipelineState failed\n");
		return nullptr;
	}
	ID3D12PipelineState* result = pipeline.Get();
	m_Pipelines.emplace(key, pipeline);
	return result;
}

// 覚えておいた状態を、まとめてコマンドリストに書く
bool Renderer::ApplyDrawState()
{
	if (!m_Recording || m_CurrentVS == nullptr || m_CurrentPS == nullptr ||
		!m_CurrentVS->IsValid() || !m_CurrentPS->IsValid())
	{
		return false;
	}
	ID3D12PipelineState* pipeline = GetPipelineState();
	if (pipeline == nullptr)
	{
		return false;
	}
	if (pipeline != m_BoundPipeline)
	{
		m_CommandList->SetPipelineState(pipeline);
		m_BoundPipeline = pipeline;
	}
	if (m_CurrentTopology != m_BoundTopology)
	{
		m_CommandList->IASetPrimitiveTopology(m_CurrentTopology);
		m_BoundTopology = m_CurrentTopology;
	}

	for (UINT i = 0; i < kVSConstantSlots; ++i)
	{
		if (m_VSConstants[i] != 0)
		{
			m_CommandList->SetGraphicsRootConstantBufferView(RootVS_B0 + i, m_VSConstants[i]);
		}
	}
	if (m_PSConstants != 0)
	{
		m_CommandList->SetGraphicsRootConstantBufferView(RootPS_B0, m_PSConstants);
	}
	m_CommandList->SetGraphicsRootDescriptorTable(RootPS_T0, m_CurrentTexture);
	m_CommandList->IASetVertexBuffers(0, 1, &m_CurrentVertexBuffer);
	return true;
}

void Renderer::Draw(UINT vertexCount, UINT startVertex)
{
	if (vertexCount == 0 || !ApplyDrawState())
	{
		return;
	}
	m_CommandList->DrawInstanced(vertexCount, 1, startVertex, 0);
}

void Renderer::DrawIndexed(UINT indexCount, UINT startIndex, INT baseVertex)
{
	if (indexCount == 0 || !ApplyDrawState())
	{
		return;
	}
	m_CommandList->IASetIndexBuffer(&m_CurrentIndexBuffer);
	m_CommandList->DrawIndexedInstanced(indexCount, 1, startIndex, baseVertex, 0);
}
