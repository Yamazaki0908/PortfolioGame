#include "DebugDraw.h"

#include "Renderer.h"

using namespace DirectX::SimpleMath;

void DebugDraw::Init()
{
	if (m_Initialized)
	{
		return;
	}

	// 最大数ぶんの頂点バッファを最初に 1 回だけ作っておき、
	// 毎フレームは使った分の頂点だけを書き換える(毎フレーム作り直すと重い)
	std::vector<VERTEX_3D> initialVertices(MaxVertexCount);
	m_VertexBuffer.Create(initialVertices);
	// ライトの影響を受けない、頂点の色そのままのシェーダー
	m_Shader.Create("shader/unlitTextureVS.hlsl", "shader/unlitTexturePS.hlsl");
	m_LineVertices.reserve(MaxVertexCount);
	m_Initialized = true;
}

void DebugDraw::Uninit()
{
	m_LineVertices.clear();
	m_Initialized = false;
}

void DebugDraw::BeginFrame()
{
	m_LineVertices.clear();
}

void DebugDraw::AddLine(const Vector3& start, const Vector3& end, const Color& color)
{
	// 最大数を超える線は捨てる(バッファからあふれないように)
	if (!m_Initialized || m_LineVertices.size() + 2 > MaxVertexCount)
	{
		return;
	}

	VERTEX_3D startVertex{};
	startVertex.position = start;
	startVertex.normal = Vector3(0.0f, 0.0f, 0.0f);
	startVertex.color = color;
	startVertex.uv = Vector2(0.0f, 0.0f);

	VERTEX_3D endVertex = startVertex;
	endVertex.position = end;

	// 2 頂点で線 1 本(LINELIST)
	m_LineVertices.push_back(startVertex);
	m_LineVertices.push_back(endVertex);
}

void DebugDraw::Draw(Camera* camera)
{
	if (!m_Initialized || camera == nullptr || m_LineVertices.empty())
	{
		return;
	}

	camera->SetCamera();
	// 線の頂点はワールド座標で作っているので、ワールド行列は単位行列
	Matrix worldMatrix = Matrix::Identity;
	Renderer::SetWorldMatrix(&worldMatrix);
	m_VertexBuffer.Modify(m_LineVertices);

	ID3D11DeviceContext* deviceContext = Renderer::GetDeviceContext();
	// 2 頂点ずつを 1 本の線として描く
	deviceContext->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_LINELIST);
	m_Shader.SetGPU();
	m_VertexBuffer.SetGPU();
	deviceContext->Draw(static_cast<UINT>(m_LineVertices.size()), 0);
}
