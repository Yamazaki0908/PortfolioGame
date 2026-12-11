#include "StaticModel.h"
#include "Renderer.h"
#include "ModelTexture.h"

#include <Windows.h>

#include <assimp/postprocess.h>
#include <assimp/material.h>
#include <assimp/scene.h>

#include <WICTextureLoader.h>

#include <filesystem>
#include <iostream>
#include <sstream>
#include <utility>

using namespace DirectX::SimpleMath;

// モデルファイルを読み込み、メッシュごとの頂点・インデックス・テクスチャを GPU に送る。
// 流れ: Assimp で読む → マテリアルごとにテクスチャを読む → メッシュごとに頂点を変換 → シェーダーを作る
void StaticModel::Init()
{
	// Assimp に読み込み時の変換をまとめて頼む
	const unsigned int flags =
		aiProcess_Triangulate |          // 四角形などの面を三角形に分ける(GPU は三角形しか描けない)
		aiProcess_GenSmoothNormals |     // 法線がなければ、なめらかな法線を作る
		aiProcess_ConvertToLeftHanded |  // DirectX と同じ左手座標系に直す
		aiProcess_PreTransformVertices;  // 親子関係の位置や回転を頂点に焼き込む(動かないモデルなので)



	// 一部のノードだけを使うときは、ノードごとにメッシュを分けたまま読む
	// (PreTransformVertices は普通、同じマテリアルのメッシュをまとめてしまうため)
	if (!m_NodeFilter.empty())
	{
		m_Importer.SetPropertyBool(AI_CONFIG_PP_PTV_KEEP_HIERARCHY, true);
	}

	// 読み込みに失敗したら、出力ウィンドウに理由を出して何も描かない
	const aiScene* scene = m_Importer.ReadFile(m_FilePath, flags);
	if (scene == nullptr ||
		(scene->mFlags & AI_SCENE_FLAGS_INCOMPLETE) != 0 ||
		scene->mRootNode == nullptr)
	{
		const std::string message =
			"Assimp load failed: " +
			std::string(m_Importer.GetErrorString()) +
			"\n";
		OutputDebugStringA(message.c_str());
		return;
	}

	// 読み込みの記録(最後にまとめて出力ウィンドウとコンソールに出す)
	std::ostringstream output;
	output << "Assimp load succeeded\n";
	output << "Meshes: " << scene->mNumMeshes << "\n";
	output << "Materials: " << scene->mNumMaterials << "\n";

    m_Meshes.clear();
	m_DiffuseTextures.clear();
	m_DiffuseTextures.resize(scene->mNumMaterials);

	// テクスチャはモデルファイルと同じフォルダにある前提
	const std::filesystem::path modelDirectory =
		std::filesystem::path(m_FilePath).parent_path();

	// ---- マテリアルごとに、色のテクスチャを読み込む(埋め込み・外のファイルの両方に対応)----
	for (unsigned int i = 0; i < scene->mNumMaterials; ++i)
	{
		output << "Material[" << i << "]:\n";
		LoadModelTexture(scene, scene->mMaterials[i], modelDirectory, m_DiffuseTextures[i], output);

		// マテリアルにテクスチャの場所が書かれていないモデル用: 名前で指定したテクスチャを使う
		aiString materialName;
		scene->mMaterials[i]->Get(AI_MATKEY_NAME, materialName);
		const auto overrideTexture = m_TextureOverrides.find(materialName.C_Str());
		if (overrideTexture != m_TextureOverrides.end())
		{
			LoadTextureFile(overrideTexture->second, m_DiffuseTextures[i], output);
		}
	}

	// ---- 使うメッシュを決める(ノードの指定があれば、そのノードとその子のメッシュだけ)----
	std::vector<bool> useMesh(scene->mNumMeshes, m_NodeFilter.empty());
	if (!m_NodeFilter.empty())
	{
		const aiNode* filterNode = scene->mRootNode->FindNode(m_NodeFilter.c_str());
		std::vector<const aiNode*> stack;
		if (filterNode != nullptr)
		{
			stack.push_back(filterNode);
		}
		while (!stack.empty())
		{
			const aiNode* node = stack.back();
			stack.pop_back();
			for (unsigned int k = 0; k < node->mNumMeshes; ++k)
			{
				useMesh[node->mMeshes[k]] = true;
			}
			for (unsigned int c = 0; c < node->mNumChildren; ++c)
			{
				stack.push_back(node->mChildren[c]);
			}
		}
		output << "Node filter '" << m_NodeFilter << "'" << (filterNode != nullptr ? "" : " (not found)") << "\n";
	}

    // ---- メッシュごとに、Assimp の頂点をこのプロジェクトの頂点(VERTEX_3D)に変換する ----
    for (unsigned int i = 0; i < scene->mNumMeshes; ++i)
    {
        const aiMesh* mesh = scene->mMeshes[i];
        if (!useMesh[i])
        {
            continue; // 指定したノードに含まれないメッシュは使わない
        }
        if (!m_MaterialFilter.empty())
        {
            aiString materialName;
            scene->mMaterials[mesh->mMaterialIndex]->Get(AI_MATKEY_NAME, materialName);
            if ((m_MaterialFilter == materialName.C_Str()) != m_MaterialFilterInclude)
            {
                continue; // マテリアルの指定に合わないメッシュは使わない
            }
        }

        MeshData meshData;
        meshData.materialIndex = mesh->mMaterialIndex;
        aiString meshMaterialName;
        scene->mMaterials[mesh->mMaterialIndex]->Get(AI_MATKEY_NAME, meshMaterialName);
        meshData.materialName = meshMaterialName.C_Str();
        // 描き方の指定(ガラス・発光)があればそれに。ガラスの不透明さは頂点の色のアルファに入れる
        float vertexAlpha = 1.0f;
        const auto styleSetting = m_MaterialStyles.find(meshData.materialName);
        if (styleSetting != m_MaterialStyles.end())
        {
            meshData.style = styleSetting->second.style;
            if (meshData.style == MaterialStyle::Glass)
            {
                vertexAlpha = styleSetting->second.alpha;
            }
        }

        meshData.vertices.resize(mesh->mNumVertices);

        for (unsigned int vertexIndex = 0;
            vertexIndex < mesh->mNumVertices;
            ++vertexIndex)
        {
            VERTEX_3D vertex{};

            const aiVector3D& position =
                mesh->mVertices[vertexIndex];

            vertex.position = Vector3(
                position.x,
                position.y,
                position.z);

            if (mesh->HasNormals())
            {
                const aiVector3D& normal =
                    mesh->mNormals[vertexIndex];

                vertex.normal = Vector3(
                    normal.x,
                    normal.y,
                    normal.z);
            }
            else
            {
                // 法線がないときは、とりあえず真上向きにしておく
                vertex.normal = Vector3(0.0f, 1.0f, 0.0f);
            }

            // テクスチャのどこを貼るか(UV)。0 番目の UV だけを使う。
            if (mesh->HasTextureCoords(0))
            {
                const aiVector3D& uv =
                    mesh->mTextureCoords[0][vertexIndex];

                vertex.uv = Vector2(
                    uv.x,
                    uv.y);
            }
            else
            {
                vertex.uv = Vector2(0.0f, 0.0f);
            }

            // 頂点の色は白。シェーダーでテクスチャの色に掛けるので、白ならテクスチャの色のまま。
            // (ガラスはアルファだけ下げて、半透明にする)
            vertex.color = Color(
                1.0f,
                1.0f,
                1.0f,
                vertexAlpha);

            meshData.vertices[vertexIndex] = vertex;
        }

        for (unsigned int faceIndex = 0;
            faceIndex < mesh->mNumFaces;
            ++faceIndex)
        {
            const aiFace& face =
                mesh->mFaces[faceIndex];

            // aiProcess_Triangulate で全部の面が三角形になっているはず。
            // 点や線だけの面が混ざっていたら飛ばす。
            if (face.mNumIndices != 3)
            {
                continue;
            }

            for (unsigned int index = 0;
                index < face.mNumIndices;
                ++index)
            {
                meshData.indices.push_back(
                    face.mIndices[index]);
            }
        }

        if (meshData.vertices.empty() ||
            meshData.indices.empty())
        {
            output << "Skipped empty mesh["
                << i << "]\n";
            continue;
        }

        // GPU に頂点とインデックスを送る
        meshData.vertexBuffer.Create(
            meshData.vertices);

        meshData.indexBuffer.Create(
            meshData.indices);

        output << "GPU buffers created for Mesh["
            << i << "]\n";

        output << "Converted Mesh[" << i << "] '" << mesh->mName.C_Str() << "'"
            << " vertices=" << meshData.vertices.size()
            << " indices=" << meshData.indices.size()
            << " material=" << meshData.materialIndex
            << " '" << meshData.materialName << "'"
            << "\n";

        // GPU のバッファはコピーできないので move で入れる
        m_Meshes.push_back(std::move(meshData));
    }

	// テクスチャありのメッシュ用と、テクスチャなしのメッシュ用の 2 つのシェーダー
	m_Shader.Create(
		"shader/staticModelVS.hlsl",
		"shader/staticModelPS.hlsl"
	);
	m_UntexturedShader.Create(
		"shader/staticModelVS.hlsl",
		"shader/litColorPS.hlsl");
	// 発光のメッシュがあるモデルだけ、発光用のシェーダーも作る
	for (const MeshData& mesh : m_Meshes)
	{
		if (mesh.style == MaterialStyle::Emissive)
		{
			m_EmissiveShader.Create(
				"shader/staticModelVS.hlsl",
				"shader/emissiveModelPS.hlsl");
			break;
		}
	}

	const std::string loadLog = output.str();
	OutputDebugStringA(loadLog.c_str());
	std::cout << loadLog << std::flush;

	// 必要なもの(頂点・テクスチャ)はもう GPU に送ったので、Assimp が読み込んだデータを捨てる。
	// Mixamo のモデルは埋め込みテクスチャだけで 100MB 以上あるので、持ち続けるとメモリの無駄になる。
	m_Importer.FreeScene();
}
