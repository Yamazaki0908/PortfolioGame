#include "DebugDraw.h"

#include "Renderer.h"

using namespace DirectX::SimpleMath;

void DebugDraw::Init()
{
	if (m_Initialized)
	{
		return;
	}

	// Allocate a fixed-size dynamic buffer once. Each frame only updates the used vertices.
	std::vector<VERTEX_3D> initialVertices(MaxVertexCount);
	m_VertexBuffer.Create(initialVertices);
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
	Matrix worldMatrix = Matrix::Identity;
	Renderer::SetWorldMatrix(&worldMatrix);
	m_VertexBuffer.Modify(m_LineVertices);

	ID3D11DeviceContext* deviceContext = Renderer::GetDeviceContext();
	deviceContext->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_LINELIST);
	m_Shader.SetGPU();
	m_VertexBuffer.SetGPU();
	deviceContext->Draw(static_cast<UINT>(m_LineVertices.size()), 0);
}
