#pragma once

#include <vector>

#include "GameObject.h"
#include "IndexBuffer.h"
#include "SceneLighting.h"
#include "Shader.h"
#include "VertexBuffer.h"

// =============================================================================
// 右太もものレッグホルスター(コードで形を作る自作モデル)
//
// 箱を組み合わせて作る: 銃のスライドと引き金のまわりを包む筒 → 太ももに当てる板 →
// ベルトへつながる吊りひも。単位はセンチメートル。
// 座標は「ホルスターに入れた銃の座標」と同じ(原点 = 銃を握る所、+Z = 銃口の向き、+Y = 銃の上)。
// なので、銃をしまうと、銃のスライドがちょうどこの筒に収まる。
// 太ももは銃の左(-X)側にある(銃口を下、銃の上を前へ向けて、右太ももの外側に付けるため)。
// =============================================================================
class HolsterProp : public GameObject
{
public:
	explicit HolsterProp(SceneLighting* lighting);

	void Init() override;
	void Draw(Camera* camera) override;

	// ホルスターに入れた銃の座標(ワールド)
	void SetWorld(const DirectX::SimpleMath::Matrix& world) { m_World = world; }
	void SetVisible(bool visible) { m_Visible = visible; }

private:
	// minimum〜maximum の箱(6 面)を足す
	void AddBox(const DirectX::SimpleMath::Vector3& minimum, const DirectX::SimpleMath::Vector3& maximum,
		const DirectX::SimpleMath::Color& color);

	SceneLighting* m_Lighting = nullptr;
	DirectX::SimpleMath::Matrix m_World;
	bool m_Visible = true;

	std::vector<VERTEX_3D> m_Vertices;
	std::vector<unsigned int> m_Indices;
	VertexBuffer<VERTEX_3D> m_VertexBuffer;
	IndexBuffer m_IndexBuffer;
	Shader m_Shader;
	bool m_Ready = false;
};
