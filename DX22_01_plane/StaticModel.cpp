#include "StaticModel.h"
#include "Camera.h"
#include "Renderer.h"

using namespace DirectX::SimpleMath;

StaticModel::StaticModel(const std::string& path, SceneLighting* lighting)
	: m_Lighting(lighting), m_FilePath(path)
{

}

void StaticModel::Draw(Camera* camera)
{
	if (camera == nullptr || m_Meshes.empty() ||
		m_Lighting == nullptr || !m_Lighting->Bind())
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
