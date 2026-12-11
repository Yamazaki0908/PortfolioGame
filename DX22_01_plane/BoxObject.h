#pragma once

#include <memory>
#include <string>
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
//
// テクスチャを指定すると「テクスチャ × tint」で描く。UV はワールド座標から決めるので、
// 箱の大きさに関係なく、tileSize メートルごとに同じ模様が繰り返される
// (長い壁でも模様が伸びない。隣り合う箱どうしで模様がつながる)。
// =============================================================================

// 箱に貼るテクスチャの指定
struct BoxTexture
{
	std::wstring path;     // 画像のパス。空ならテクスチャなし
	float tileSize = 1.0f; // テクスチャ 1 枚を何メートルに貼るか
	DirectX::SimpleMath::Color tint{ 1.0f, 1.0f, 1.0f, 1.0f }; // テクスチャに掛ける色
};

class BoxObject : public GameObject
{
public:
	// bounds: 箱の範囲(ワールド座標)、collision: null なら当たり判定は登録しない
	// color: テクスチャなし(または読めなかった)ときの色
	// texture: 貼るテクスチャ。読み込みは Init で行う(Renderer の準備ができてから)
	BoxObject(const AABB& bounds,
		const DirectX::SimpleMath::Color& color,
		SceneLighting* lighting,
		CollisionWorld* collision,
		BoxTexture texture = {});

	// 頂点バッファ・インデックスバッファ・シェーダーを作る
	void Init() override;
	void Draw(Camera* camera) override;
	void Uninit() override { m_Texture.reset(); }

	const AABB& GetBounds() const { return m_Bounds; }

	// 見えなくする(拾った鍵、開いたドアなど)。当たり判定は CollisionWorld 側で切り替える。
	void SetVisible(bool visible) { m_Visible = visible; }
	bool IsVisible() const { return m_Visible; }
	// 箱を動かす(揺れる電球など)。頂点は作ったときのワールド座標のままで、描くときにこの行列を掛ける。
	// 当たり判定の箱は動かないので、当たり判定のない箱だけに使う
	void SetWorldMatrix(const DirectX::SimpleMath::Matrix& world) { m_World = world; }
	// 当たり判定に登録した箱の番号(登録していなければ -1)
	int GetColliderIndex() const { return m_ColliderIndex; }

private:
	AABB m_Bounds;
	DirectX::SimpleMath::Color m_Color;
	SceneLighting* m_Lighting = nullptr;
	BoxTexture m_TextureDesc;
	std::shared_ptr<Texture> m_Texture; // 同じ画像を使う箱どうしで共有する

	std::vector<VERTEX_3D> m_Vertices;   // 6 面 × 4 頂点 = 24 頂点
	std::vector<unsigned int> m_Indices; // 6 面 × 2 三角形 × 3 = 36 個
	VertexBuffer<VERTEX_3D> m_VertexBuffer;
	IndexBuffer m_IndexBuffer;
	Shader m_Shader;
	bool m_Ready = false; // GPU の準備ができたか(Init を 2 回呼ばれても作り直さない)
	bool m_Visible = true;
	int m_ColliderIndex = -1;
	DirectX::SimpleMath::Matrix m_World = DirectX::SimpleMath::Matrix::Identity;
};
