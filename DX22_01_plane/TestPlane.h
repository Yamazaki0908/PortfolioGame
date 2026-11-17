#pragma once

#include <memory>

#include "VertexBuffer.h"
#include "IndexBuffer.h"
#include "Camera.h"
#include "Shader.h"
#include "GameObject.h"
#include "SceneLighting.h"

//-----------------------------------------------------------------------------
// TestPlane クラス(テクスチャ付きの床。今のステージでは使っていない)
//-----------------------------------------------------------------------------
class TestPlane : public GameObject{

	// 頂点データ
	std::vector<VERTEX_3D> m_Vertices;

	// インデックスデータ
	std::vector<unsigned int> m_Indices;

	// 描画の為の情報(メッシュに関わる情報)
	IndexBuffer	 m_IndexBuffer; // インデックスバッファ
	VertexBuffer<VERTEX_3D>	m_VertexBuffer; // 頂点バッファ

	// 描画の為の情報(見た目に関わる部分)
	Shader m_Shader; // シェーダー
	Shader m_UntexturedShader;
	std::shared_ptr<Texture> m_Texture;
	SceneLighting* m_Lighting = nullptr;

public:
	explicit TestPlane(SceneLighting* lighting);
	void Init() override;
	void Update() override;
	void Draw(Camera* cam) override;
	void Uninit() override;
};
