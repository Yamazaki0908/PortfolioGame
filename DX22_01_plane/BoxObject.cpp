#include "BoxObject.h"

#include <cmath>

#include "Camera.h"
#include "Renderer.h"

using DirectX::SimpleMath::Color;
using DirectX::SimpleMath::Matrix;
using DirectX::SimpleMath::Vector2;
using DirectX::SimpleMath::Vector3;

BoxObject::BoxObject(const AABB& bounds, const Color& color,
	SceneLighting* lighting, CollisionWorld* collision)
	: m_Color(color), m_Lighting(lighting)
{
	m_Bounds.min = Vector3::Min(bounds.min, bounds.max);
	m_Bounds.max = Vector3::Max(bounds.min, bounds.max);

	if (collision != nullptr)
	{
		collision->AddBox(m_Bounds);
	}
}

void BoxObject::Init()
{
	if (m_Ready)
	{
		return;
	}

	const Vector3 center = m_Bounds.GetCenter();
	const Vector3 extents = m_Bounds.GetExtents();

	// Each face gets its own 4 vertices so normals stay flat per face.
	struct Face { Vector3 normal; Vector3 u; Vector3 v; };
	const Face faces[6] =
	{
		{ Vector3(1, 0, 0), Vector3(0, 0, 1), Vector3(0, 1, 0) },
		{ Vector3(-1, 0, 0), Vector3(0, 0, 1), Vector3(0, 1, 0) },
		{ Vector3(0, 1, 0), Vector3(1, 0, 0), Vector3(0, 0, 1) },
		{ Vector3(0, -1, 0), Vector3(1, 0, 0), Vector3(0, 0, 1) },
		{ Vector3(0, 0, 1), Vector3(1, 0, 0), Vector3(0, 1, 0) },
		{ Vector3(0, 0, -1), Vector3(1, 0, 0), Vector3(0, 1, 0) },
	};

	m_Vertices.clear();
	m_Indices.clear();
	for (const Face& face : faces)
	{
		const Vector3 faceCenter =
			center + face.normal * std::fabs(face.normal.Dot(extents));
		const Vector3 u = face.u * face.u.Dot(extents);
		const Vector3 v = face.v * face.v.Dot(extents);
		const Vector3 corners[4] =
		{
			faceCenter - u - v,
			faceCenter + u - v,
			faceCenter + u + v,
			faceCenter - u + v,
		};

		const unsigned int base = static_cast<unsigned int>(m_Vertices.size());
		for (const Vector3& corner : corners)
		{
			VERTEX_3D vertex{};
			vertex.position = corner;
			vertex.normal = face.normal;
			vertex.color = m_Color;
			vertex.uv = Vector2(0.0f, 0.0f);
			m_Vertices.push_back(vertex);
		}

		// Back faces are culled, so the winding must face outward. Check it
		// instead of hand-ordering all six faces.
		const Vector3 winding =
			(corners[1] - corners[0]).Cross(corners[2] - corners[0]);
		if (winding.Dot(face.normal) > 0.0f)
		{
			m_Indices.insert(m_Indices.end(),
				{ base, base + 1, base + 2, base, base + 2, base + 3 });
		}
		else
		{
			m_Indices.insert(m_Indices.end(),
				{ base, base + 2, base + 1, base, base + 3, base + 2 });
		}
	}

	m_VertexBuffer.Create(m_Vertices);
	m_IndexBuffer.Create(m_Indices);
	m_Shader.Create("shader/staticModelVS.hlsl", "shader/litColorPS.hlsl");
	m_Ready = true;
}

void BoxObject::Draw(Camera* camera)
{
	if (!m_Ready || camera == nullptr ||
		m_Lighting == nullptr || !m_Lighting->Bind())
	{
		return;
	}

	camera->SetCamera();

	// Vertices are already in world space.
	Matrix worldMatrix = Matrix::Identity;
	Renderer::SetWorldMatrix(&worldMatrix);

	ID3D11DeviceContext* deviceContext = Renderer::GetDeviceContext();
	deviceContext->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
	m_Shader.SetGPU();
	m_VertexBuffer.SetGPU();
	m_IndexBuffer.SetGPU();
	deviceContext->DrawIndexed(static_cast<UINT>(m_Indices.size()), 0, 0);
}
