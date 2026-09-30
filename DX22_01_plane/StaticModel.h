#pragma once

#include "IndexBuffer.h"
#include "VertexBuffer.h"

#include <string>
#include <vector>

#include <assimp/Importer.hpp>

#include "GameObject.h"
#include "Renderer.h"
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

	struct LightData
	{
		DirectX::XMFLOAT4 direction{1.0f,-1.0f,0.0f,0.0f};
		DirectX::XMFLOAT4 color{ 1.0f,1.0f,1.0f,0.0f};
		DirectX::XMFLOAT4 ambient{ 0.2f,0.2f,0.2f,0.0f };
	};

	LightData m_LightData;
	Microsoft::WRL::ComPtr<ID3D11Buffer> m_LightBuffer;
public:
	explicit StaticModel(const std::string& path);

	void Init() override;
	void Draw(Camera* camera) override;
	void SetLight(
		const DirectX::SimpleMath::Vector3& direction,
		const DirectX::SimpleMath::Vector3& color,
		float ambient);

private:
	std::string m_FilePath;
	Assimp::Importer m_Importer;

	std::vector<MeshData> m_Meshes;
	std::vector<Microsoft::WRL::ComPtr<ID3D11ShaderResourceView>> m_DiffuseTextures;
	Shader m_Shader;
	Shader m_UntexturedShader;
};
