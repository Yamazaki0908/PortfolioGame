#include "DebugDraw.h"

#include <algorithm>
#include <cmath>

#include "Renderer.h"

using namespace DirectX::SimpleMath;

namespace
{
	constexpr float kPi = 3.14159265359f;
	constexpr float kTwoPi = 6.28318530718f;
	constexpr float kEpsilon = 0.0001f;

	bool BuildBasis(const Vector3& axis, Vector3& basisU, Vector3& basisV)
	{
		Vector3 normal = axis;
		if (normal.Length() < kEpsilon)
		{
			return false;
		}

		normal.Normalize();

		// Choose a reference vector that is not parallel to the axis.
		const Vector3 reference =
			std::fabs(normal.y) < 0.9f ? Vector3(0.0f, 1.0f, 0.0f) : Vector3(1.0f, 0.0f, 0.0f);

		normal.Cross(reference, basisU);
		basisU.Normalize();
		normal.Cross(basisU, basisV);
		basisV.Normalize();
		return true;
	}

	std::vector<Vector3> MakeRing(const Vector3& center,
		const Vector3& basisU,
		const Vector3& basisV,
		float radius,
		int segments)
	{
		std::vector<Vector3> ring;
		if (radius <= kEpsilon)
		{
			return ring;
		}

		ring.reserve(static_cast<std::size_t>(segments));
		for (int i = 0; i < segments; ++i)
		{
			const float angle = kTwoPi * static_cast<float>(i) / static_cast<float>(segments);
			ring.push_back(center + basisU * (std::cos(angle) * radius) + basisV * (std::sin(angle) * radius));
		}
		return ring;
	}

	void AddClosedRing(DebugDraw& debugDraw,
		const std::vector<Vector3>& ring,
		const Color& color)
	{
		if (ring.size() < 2)
		{
			return;
		}

		for (std::size_t i = 0; i < ring.size(); ++i)
		{
			debugDraw.AddLine(ring[i], ring[(i + 1) % ring.size()], color);
		}
	}

	void ConnectRings(DebugDraw& debugDraw,
		const std::vector<Vector3>& previous,
		const std::vector<Vector3>& current,
		const Color& color)
	{
		const std::size_t count = (std::min)(previous.size(), current.size());
		for (std::size_t i = 0; i < count; ++i)
		{
			debugDraw.AddLine(previous[i], current[i], color);
		}
	}

	void AddCircle(DebugDraw& debugDraw,
		const Vector3& center,
		const Vector3& normal,
		float radius,
		int segments,
		const Color& color)
	{
		Vector3 basisU;
		Vector3 basisV;
		if (!BuildBasis(normal, basisU, basisV))
		{
			return;
		}

		AddClosedRing(debugDraw, MakeRing(center, basisU, basisV, radius, segments), color);
	}
}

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

void DebugDraw::AddSphere(const Vector3& center,
	float radius,
	const Color& color,
	int segments,
	int rings)
{
	segments = (std::max)(3, segments);
	rings = (std::max)(2, rings);
	if (radius <= kEpsilon)
	{
		return;
	}

	// Latitude rings around the Y axis.
	for (int ring = 1; ring < rings; ++ring)
	{
		const float latitude = kPi * static_cast<float>(ring) / static_cast<float>(rings);
		const float y = std::cos(latitude) * radius;
		const float ringRadius = std::sin(latitude) * radius;
		AddCircle(*this, center + Vector3(0.0f, y, 0.0f), Vector3(0.0f, 1.0f, 0.0f), ringRadius, segments, color);
	}

	// Three great circles make the sphere's orientation easy to read.
	AddCircle(*this, center, Vector3(1.0f, 0.0f, 0.0f), radius, segments, color);
	AddCircle(*this, center, Vector3(0.0f, 1.0f, 0.0f), radius, segments, color);
	AddCircle(*this, center, Vector3(0.0f, 0.0f, 1.0f), radius, segments, color);
}

void DebugDraw::AddCone(const Vector3& apex,
	const Vector3& direction,
	float height,
	float radius,
	const Color& color,
	int segments)
{
	segments = (std::max)(3, segments);
	if (height <= kEpsilon || radius <= kEpsilon)
	{
		return;
	}

	Vector3 axis = direction;
	if (axis.Length() < kEpsilon)
	{
		return;
	}
	axis.Normalize();

	Vector3 basisU;
	Vector3 basisV;
	if (!BuildBasis(axis, basisU, basisV))
	{
		return;
	}

	const Vector3 baseCenter = apex + axis * height;
	const std::vector<Vector3> baseRing = MakeRing(baseCenter, basisU, basisV, radius, segments);
	AddClosedRing(*this, baseRing, color);
	for (const Vector3& basePoint : baseRing)
	{
		AddLine(apex, basePoint, color);
	}
}

void DebugDraw::AddCapsule(const Vector3& start,
	const Vector3& end,
	float radius,
	const Color& color,
	int segments,
	int hemisphereRings)
{
	segments = (std::max)(3, segments);
	hemisphereRings = (std::max)(1, hemisphereRings);
	if (radius <= kEpsilon)
	{
		return;
	}

	Vector3 axis = end - start;
	if (axis.Length() < kEpsilon)
	{
		AddSphere(start, radius, color, segments, hemisphereRings * 2);
		return;
	}
	axis.Normalize();

	Vector3 basisU;
	Vector3 basisV;
	if (!BuildBasis(axis, basisU, basisV))
	{
		return;
	}

	const std::vector<Vector3> startCylinderRing = MakeRing(start, basisU, basisV, radius, segments);
	const std::vector<Vector3> endCylinderRing = MakeRing(end, basisU, basisV, radius, segments);
	AddClosedRing(*this, startCylinderRing, color);
	AddClosedRing(*this, endCylinderRing, color);
	ConnectRings(*this, startCylinderRing, endCylinderRing, color);

	std::vector<Vector3> previousStart = startCylinderRing;
	std::vector<Vector3> previousEnd = endCylinderRing;
	for (int ring = 1; ring <= hemisphereRings; ++ring)
	{
		const float angle = (kPi * 0.5f) * static_cast<float>(ring) / static_cast<float>(hemisphereRings);
		const float ringRadius = std::cos(angle) * radius;
		const Vector3 startCenter = start - axis * (std::sin(angle) * radius);
		const Vector3 endCenter = end + axis * (std::sin(angle) * radius);

		if (ringRadius > kEpsilon)
		{
			const std::vector<Vector3> currentStart = MakeRing(startCenter, basisU, basisV, ringRadius, segments);
			const std::vector<Vector3> currentEnd = MakeRing(endCenter, basisU, basisV, ringRadius, segments);
			AddClosedRing(*this, currentStart, color);
			AddClosedRing(*this, currentEnd, color);
			ConnectRings(*this, previousStart, currentStart, color);
			ConnectRings(*this, previousEnd, currentEnd, color);
			previousStart = currentStart;
			previousEnd = currentEnd;
		}
		else
		{
			const Vector3 startTip = start - axis * radius;
			const Vector3 endTip = end + axis * radius;
			for (const Vector3& previousPoint : previousStart)
			{
				AddLine(previousPoint, startTip, color);
			}
			for (const Vector3& previousPoint : previousEnd)
			{
				AddLine(previousPoint, endTip, color);
			}
		}
	}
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
