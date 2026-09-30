#include "StaticModel.h"
#include "Camera.h"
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

StaticModel::StaticModel(const std::string& path)
	: m_FilePath(path)
{

}

void StaticModel::SetLight(
	const Vector3& direction,
	const Vector3& color,
	float ambient)
{
	if (direction.LengthSquared() > 0.000001f)
	{
		m_LightData.direction = DirectX::XMFLOAT4(
			direction.x, direction.y, direction.z, 0.0f);
	}
	m_LightData.color = DirectX::XMFLOAT4(
		color.x, color.y, color.z, 0.0f);
	m_LightData.ambient = DirectX::XMFLOAT4(
		ambient, ambient, ambient, 0.0f);
}

void StaticModel::Init()
{
	const unsigned int flags =
		aiProcess_Triangulate |
		aiProcess_GenSmoothNormals |
		aiProcess_ConvertToLeftHanded |
		aiProcess_PreTransformVertices;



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

	std::ostringstream output;
	output << "Assimp load succeeded\n";
	output << "Meshes: " << scene->mNumMeshes << "\n";
	output << "Materials: " << scene->mNumMaterials << "\n";

    m_Meshes.clear();
	m_DiffuseTextures.clear();
	m_DiffuseTextures.resize(scene->mNumMaterials);

	const std::filesystem::path modelDirectory =
		std::filesystem::path(m_FilePath).parent_path();

	for (unsigned int i = 0; i < scene->mNumMaterials; ++i)
	{
		const aiMaterial* material = scene->mMaterials[i];
		aiString textureName;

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

		if (textureName.data[0] == '*')
		{
			output << "Material[" << i << "] uses an embedded texture\n";
			continue;
		}

		// FBX may contain absolute paths from the source machine. Use the local filename.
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
                vertex.normal = Vector3(0.0f, 1.0f, 0.0f);
            }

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

            // White keeps the texture's original colors unchanged.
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

            // aiProcess_Triangulate should make every face a triangle.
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

        m_Meshes.push_back(std::move(meshData));
    }

	m_Shader.Create(
		"shader/staticModelVS.hlsl",
		"shader/staticModelPS.hlsl"
	);
	m_UntexturedShader.Create(
		"shader/unlitTextureVS.hlsl",
		"shader/unlitTexturePS.hlsl");

	if (!Renderer::CreateConstantBuffer(
		sizeof(LightData),
		m_LightBuffer.GetAddressOf()))
	{
		OutputDebugStringA("Light buffer creation failed\n");
		return;
	}

	const std::string loadLog = output.str();
	OutputDebugStringA(loadLog.c_str());
	std::cout << loadLog << std::flush;
}

void StaticModel::Draw(Camera* camera)
{
	if (camera == nullptr || m_Meshes.empty())
	{
		return;
	}

	camera->SetCamera();

	Matrix worldMatrix = GetTransform().GetWorldMatrix();
	Renderer::SetWorldMatrix(&worldMatrix);

	ID3D11DeviceContext* deviceContext =
		Renderer::GetDeviceContext();

	deviceContext->IASetPrimitiveTopology(
		D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);

	deviceContext->UpdateSubresource(m_LightBuffer.Get(), 0, nullptr, &m_LightData, 0, 0);
	ID3D11Buffer* lightBuffer = m_LightBuffer.Get();
	deviceContext->PSSetConstantBuffers(0, 1, &lightBuffer);

	// SetGPU() is not const because it updates the D3D11 context.
	for (MeshData& mesh : m_Meshes)
	{
		mesh.vertexBuffer.SetGPU();
		mesh.indexBuffer.SetGPU();

		ID3D11ShaderResourceView* texture = nullptr;
		if (mesh.materialIndex < m_DiffuseTextures.size())
		{
			texture = m_DiffuseTextures[mesh.materialIndex].Get();
		}

		if (texture != nullptr)
		{
			m_Shader.SetGPU();
		}
		else
		{
			m_UntexturedShader.SetGPU();
		}
		deviceContext->PSSetShaderResources(0, 1, &texture);

		deviceContext->DrawIndexed(
			static_cast<UINT>(mesh.indices.size()),
			0,
			0);
	}
}
