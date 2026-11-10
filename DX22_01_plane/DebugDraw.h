#pragma once

#include <cstddef>
#include <vector>

#include "Camera.h"
#include "Shader.h"
#include "VertexBuffer.h"

// Collects simple wireframe primitives and renders them in one line-list draw.
class DebugDraw
{
private:
	static constexpr std::size_t MaxVertexCount = 8192;

	std::vector<VERTEX_3D> m_LineVertices;
	VertexBuffer<VERTEX_3D> m_VertexBuffer;
	Shader m_Shader;
	bool m_Initialized = false;

public:
	void Init();
	void Uninit();

	void BeginFrame();
	void AddLine(const DirectX::SimpleMath::Vector3& start,
		const DirectX::SimpleMath::Vector3& end,
		const DirectX::SimpleMath::Color& color);

	void AddSphere(const DirectX::SimpleMath::Vector3& center,
		float radius,
		const DirectX::SimpleMath::Color& color,
		int segments = 16,
		int rings = 8);

	void AddCone(const DirectX::SimpleMath::Vector3& apex,
		const DirectX::SimpleMath::Vector3& direction,
		float height,
		float radius,
		const DirectX::SimpleMath::Color& color,
		int segments = 16);

	void AddBox(const DirectX::SimpleMath::Vector3& min,
		const DirectX::SimpleMath::Vector3& max,
		const DirectX::SimpleMath::Color& color);

	void AddCapsule(const DirectX::SimpleMath::Vector3& start,
		const DirectX::SimpleMath::Vector3& end,
		float radius,
		const DirectX::SimpleMath::Color& color,
		int segments = 16,
		int hemisphereRings = 4);

	void Draw(Camera* camera);
};
