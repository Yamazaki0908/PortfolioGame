#pragma once

#include "IndexBuffer.h"
#include "VertexBuffer.h"

#include <string>
#include <vector>

#include <assimp/Importer.hpp>

#include "GameObject.h"
#include "Renderer.h"
#include "SceneLighting.h"
#include "Shader.h"

// =============================================================================
// 動かないモデル(スタティックメッシュ)
//
// Assimp で FBX などのモデルファイルを読み込み、ライトを当てて描く。
// モデルは複数のメッシュ(部品)でできていて、メッシュごとに使うテクスチャが違う。
//   - 読み込み: StaticModelLoad.cpp の Init
//   - 描画:     StaticModel.cpp の Draw
// =============================================================================
class StaticModel : public GameObject
{
private:
	// 1 つのメッシュ(部品)の頂点と、GPU に送ったバッファ
	struct MeshData
	{
		std::vector<VERTEX_3D> vertices;
		std::vector<unsigned int> indices; // 三角形ごとに 3 つの頂点番号
		unsigned int materialIndex = 0;    // どのマテリアル(テクスチャ)を使うか
		VertexBuffer<VERTEX_3D> vertexBuffer;
		IndexBuffer indexBuffer;
	};

	SceneLighting* m_Lighting = nullptr;
public:
	// path: モデルファイルの場所(作業ディレクトリからの相対パス)
	StaticModel(const std::string& path, SceneLighting* lighting);

	void Init() override;
	void Draw(Camera* camera) override;

	// 読み込んだ全頂点を囲む箱(ワールド座標)。当たり判定を作るのに使う。
	// モデルが読み込まれる前は false を返す。
	bool GetWorldBounds(DirectX::SimpleMath::Vector3& outMin,
		DirectX::SimpleMath::Vector3& outMax) const;

	// 読み込みに成功したか(ファイルがないときは false。代わりの見た目を出すのに使う)
	bool IsLoaded() const { return !m_Meshes.empty(); }
	// false にすると描かない(三人称カメラが体のすぐ近くまで寄ったときなど)
	void SetVisible(bool visible) { m_Visible = visible; }

private:
	bool m_Visible = true;
	std::string m_FilePath;
	Assimp::Importer m_Importer;

	std::vector<MeshData> m_Meshes;
	// マテリアルの番号ごとのテクスチャ(テクスチャがないマテリアルは null)
	std::vector<Microsoft::WRL::ComPtr<ID3D11ShaderResourceView>> m_DiffuseTextures;
	Shader m_Shader;           // テクスチャありのメッシュ用
	Shader m_UntexturedShader; // テクスチャなしのメッシュ用(頂点の色だけで描く)
};
