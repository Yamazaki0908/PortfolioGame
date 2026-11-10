#pragma once

#include <vector>

#include "Collision.h"
#include "GameObject.h"
#include "IndexBuffer.h"
#include "SceneLighting.h"
#include "Shader.h"
#include "VertexBuffer.h"

// Solid, lit box used for walls and obstacles. When a CollisionWorld is given,
// the same box is registered as a collider so what you see is what you hit.
class BoxObject : public GameObject
{
public:
	BoxObject(const AABB& bounds,
		const DirectX::SimpleMath::Color& color,
		SceneLighting* lighting,
		CollisionWorld* collision);

	void Init() override;
	void Draw(Camera* camera) override;

	const AABB& GetBounds() const { return m_Bounds; }

private:
	AABB m_Bounds;
	DirectX::SimpleMath::Color m_Color;
	SceneLighting* m_Lighting = nullptr;

	std::vector<VERTEX_3D> m_Vertices;
	std::vector<unsigned int> m_Indices;
	VertexBuffer<VERTEX_3D> m_VertexBuffer;
	IndexBuffer m_IndexBuffer;
	Shader m_Shader;
	bool m_Ready = false;
};
