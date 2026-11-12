#include "StaticModel.h"
#include "Renderer.h"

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

	// ---- マテリアルごとに、色のテクスチャを読み込む ----
	for (unsigned int i = 0; i < scene->mNumMaterials; ++i)
	{
		const aiMaterial* material = scene->mMaterials[i];
		aiString textureName;

		// 古い形式は DIFFUSE、新しい形式(PBR)は BASE_COLOR に色のテクスチャが入っている

		aiReturn result = material->GetTexture(
			aiTextureType_DIFFUSE, 0, &textureName);
		if (result != AI_SUCCESS)
		{
			result = material->GetTexture(
				aiTextureType_BASE_COLOR, 0, &textureName);
		}

		if (result != AI_SUCCESS || textureName.length == 0)
		{
			output << "Material[" << i << "] has no color texture\n";
			continue;
		}

		// 名前が * で始まるのは、モデルファイルの中に埋め込まれたテクスチャ(今は未対応)
		if (textureName.data[0] == '*')
		{
			output << "Material[" << i << "] uses an embedded texture\n";
			continue;
		}

		// FBX には、モデルを作った人の PC の絶対パス(C:\Users\... など)が入っていることがある。
		// そのままでは見つからないので、ファイル名だけを取り出してモデルと同じフォルダから読む。
		// WIC は PNG / JPG などを読める Windows の機能。
		const std::filesystem::path imagePath = modelDirectory /
			std::filesystem::path(textureName.C_Str()).filename();
		const HRESULT hr = DirectX::CreateWICTextureFromFile(
			Renderer::GetDevice(),
			imagePath.wstring().c_str(),
			nullptr,
			m_DiffuseTextures[i].GetAddressOf());

		if (FAILED(hr))
		{
			m_DiffuseTextures[i].Reset();
			output << "Texture load failed: " << imagePath.string()
				<< " HRESULT=0x" << std::hex
				<< static_cast<unsigned int>(hr) << std::dec << "\n";
			continue;
		}

		output << "Texture loaded: " << imagePath.string() << "\n";
	}

    // ---- メッシュごとに、Assimp の頂点をこのプロジェクトの頂点(VERTEX_3D)に変換する ----
    for (unsigned int i = 0; i < scene->mNumMeshes; ++i)
    {
        const aiMesh* mesh = scene->mMeshes[i];

        MeshData meshData;
        meshData.materialIndex = mesh->mMaterialIndex;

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
            vertex.color = Color(
                1.0f,
                1.0f,
                1.0f,
                1.0f);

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

        output << "Converted Mesh[" << i << "]"
            << " vertices=" << meshData.vertices.size()
            << " indices=" << meshData.indices.size()
            << " material=" << meshData.materialIndex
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

	const std::string loadLog = output.str();
	OutputDebugStringA(loadLog.c_str());
	std::cout << loadLog << std::flush;
}
