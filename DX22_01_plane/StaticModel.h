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

class StaticModel : public GameObject
{
private:
	struct MeshData
	{
		std::vector<VERTEX_3D> vertices;
		std::vector<unsigned int> indices;
		unsigned int materialIndex = 0;
		VertexBuffer<VERTEX_3D> vertexBuffer;
		IndexBuffer indexBuffer;
	};

	SceneLighting* m_Lighting = nullptr;
public:
	StaticModel(const std::string& path, SceneLighting* lighting);

	void Init() override;
	void Draw(Camera* camera) override;

	// World-space box around every loaded vertex. False until a model loads.
	bool GetWorldBounds(DirectX::SimpleMath::Vector3& outMin,
		DirectX::SimpleMath::Vector3& outMax) const;

private:
	std::string m_FilePath;
	Assimp::Importer m_Importer;

	std::vector<MeshData> m_Meshes;
	std::vector<Microsoft::WRL::ComPtr<ID3D11ShaderResourceView>> m_DiffuseTextures;
	Shader m_Shader;
	Shader m_UntexturedShader;
};
