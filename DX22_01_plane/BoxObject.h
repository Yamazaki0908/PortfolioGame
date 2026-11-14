#pragma once

#include <vector>

#include "Collision.h"
#include "GameObject.h"
#include "IndexBuffer.h"
#include "SceneLighting.h"
#include "Shader.h"
#include "VertexBuffer.h"

// =============================================================================
// 箱のオブジェクト(壁・障害物)
//
// ライトで照らされる、色付きの箱を描く。CollisionWorld を渡すと、
// 同じ大きさの箱を当たり判定にも登録する。見た目と当たり判定が同じ箱から
// 作られるので、「見えている所でぶつかる」がずれない。
// =============================================================================
class BoxObject : public GameObject
{
public:
	// bounds: 箱の範囲(ワールド座標)、collision: null なら当たり判定は登録しない
	BoxObject(const AABB& bounds,
		const DirectX::SimpleMath::Color& color,
		SceneLighting* lighting,
		CollisionWorld* collision);

	// 頂点バッファ・インデックスバッファ・シェーダーを作る
	void Init() override;
	void Draw(Camera* camera) override;

	const AABB& GetBounds() const { return m_Bounds; }

	// 見えなくする(拾った鍵、開いたドアなど)。当たり判定は CollisionWorld 側で切り替える。
	void SetVisible(bool visible) { m_Visible = visible; }
	bool IsVisible() const { return m_Visible; }
	// 当たり判定に登録した箱の番号(登録していなければ -1)
	int GetColliderIndex() const { return m_ColliderIndex; }

private:
	AABB m_Bounds;
	DirectX::SimpleMath::Color m_Color;
	SceneLighting* m_Lighting = nullptr;

	std::vector<VERTEX_3D> m_Vertices;   // 6 面 × 4 頂点 = 24 頂点
	std::vector<unsigned int> m_Indices; // 6 面 × 2 三角形 × 3 = 36 個
	VertexBuffer<VERTEX_3D> m_VertexBuffer;
	IndexBuffer m_IndexBuffer;
	Shader m_Shader;
	bool m_Ready = false; // GPU の準備ができたか(Init を 2 回呼ばれても作り直さない)
	bool m_Visible = true;
	int m_ColliderIndex = -1;
};
