#pragma once

#include <vector>

#include "GameObject.h"
#include "IndexBuffer.h"
#include "SceneLighting.h"
#include "Shader.h"
#include "VertexBuffer.h"

// =============================================================================
// 懐中電灯の小物(コードで形を作る自作モデル)
//
// 円柱をいくつか組み合わせて作る: 持ち手(細い筒)→ 広がる首 → ライトの頭 → レンズ。
// 単位はセンチメートル(Mixamo のキャラクターと同じ)。+Z が光の出る向きで、
// 原点が手で握る位置。Game が手の骨の位置からワールド行列を作って SetWorld で渡す。
//
// レンズは点灯・消灯で色を変える。点灯中は 1 より大きい色にして、暗闇でも光って見える。
// =============================================================================
class FlashlightProp : public GameObject
{
public:
	explicit FlashlightProp(SceneLighting* lighting);

	void Init() override;
	void Draw(Camera* camera) override;

	// 手の骨から作ったワールド行列(この小物の原点 = 握る位置)
	void SetWorld(const DirectX::SimpleMath::Matrix& world) { m_World = world; }
	void SetLightOn(bool on) { m_LightOn = on; }
	void SetVisible(bool visible) { m_Visible = visible; }

	// 光が出る位置(レンズの中心)と向き(ワールド)。SceneLighting の懐中電灯に使う
	DirectX::SimpleMath::Vector3 GetLensPosition() const;
	DirectX::SimpleMath::Vector3 GetBeamDirection() const;

	// レンズの中心(この小物の座標で、原点から +Z 方向の距離。センチメートル)
	static constexpr float kLensZ = 15.5f;

private:
	// z0〜z1 の円筒(半径は r0 から r1 へ変わる)を足す。capStart / capEnd でふたを付ける
	void AddCylinder(float r0, float r1, float z0, float z1,
		const DirectX::SimpleMath::Color& color, bool capStart, bool capEnd);
	void AddTriangle(unsigned int a, unsigned int b, unsigned int c,
		const DirectX::SimpleMath::Vector3& outward, std::vector<unsigned int>& indices);

	SceneLighting* m_Lighting = nullptr;
	DirectX::SimpleMath::Matrix m_World;
	bool m_LightOn = true;
	bool m_Visible = true;

	std::vector<VERTEX_3D> m_Vertices;
	std::vector<unsigned int> m_BodyIndices;    // 持ち手・首・頭
	std::vector<unsigned int> m_LensOnIndices;  // 点灯中のレンズ
	std::vector<unsigned int> m_LensOffIndices; // 消灯中のレンズ
	std::vector<unsigned int>* m_Target = nullptr; // AddCylinder の書き込み先

	VertexBuffer<VERTEX_3D> m_VertexBuffer;
	IndexBuffer m_BodyBuffer;
	IndexBuffer m_LensOnBuffer;
	IndexBuffer m_LensOffBuffer;
	Shader m_Shader;
	bool m_Ready = false;
};
