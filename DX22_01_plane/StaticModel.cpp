#include "StaticModel.h"
#include "Camera.h"
#include "Renderer.h"

using namespace DirectX::SimpleMath;

StaticModel::StaticModel(const std::string& path, SceneLighting* lighting)
	: m_Lighting(lighting), m_FilePath(path)
{
	// 読み込みは Init で行う(GPU の準備ができてから)
}

bool StaticModel::GetWorldBounds(Vector3& outMin, Vector3& outMax) const
{
	// 全メッシュの全頂点をワールド座標に変換して、一番小さい値と一番大きい値を集める
	const Matrix world = GetTransform().GetWorldMatrix();
	bool found = false;
	for (const MeshData& mesh : m_Meshes)
	{
		for (const VERTEX_3D& vertex : mesh.vertices)
		{
			const Vector3 position = Vector3::Transform(vertex.position, world);
			if (!found)
			{
				// 最初の頂点で初期化する
				outMin = position;
				outMax = position;
				found = true;
				continue;
			}
			outMin = Vector3::Min(outMin, position);
			outMax = Vector3::Max(outMax, position);
		}
	}
	return found;
}

bool StaticModel::GetLocalBounds(Vector3& outMin, Vector3& outMax) const
{
	bool found = false;
	for (const MeshData& mesh : m_Meshes)
	{
		for (const VERTEX_3D& vertex : mesh.vertices)
		{
			if (!found)
			{
				outMin = outMax = vertex.position;
				found = true;
				continue;
			}
			outMin = Vector3::Min(outMin, vertex.position);
			outMax = Vector3::Max(outMax, vertex.position);
		}
	}
	return found;
}

void StaticModel::Draw(Camera* camera)
{
	// ライトの定数バッファを GPU に送れなければ描かない
	if (!m_Visible || camera == nullptr || m_Meshes.empty() ||
		m_Lighting == nullptr || !m_Lighting->Bind())
	{
		return;
	}

	camera->SetCamera();

	// 位置・回転・大きさから作ったワールド行列をシェーダーへ送る
	// (手の骨にくっつけるときなどは、外から渡された行列を使う)
	Matrix worldMatrix = m_UseWorldOverride ? m_WorldOverride : GetTransform().GetWorldMatrix();
	Renderer::SetWorldMatrix(&worldMatrix);

	ID3D11DeviceContext* deviceContext =
		Renderer::GetDeviceContext();

	deviceContext->IASetPrimitiveTopology(
		D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);

	// メッシュごとにバッファとテクスチャを切り替えて描く。
	// SetGPU() は D3D11 の状態を書き換えるので const ではない(だから MeshData& で回す)。
	for (MeshData& mesh : m_Meshes)
	{
		mesh.vertexBuffer.SetGPU();
		mesh.indexBuffer.SetGPU();

		ID3D11ShaderResourceView* texture = nullptr;
		if (mesh.materialIndex < m_DiffuseTextures.size())
		{
			texture = m_DiffuseTextures[mesh.materialIndex].Get();
		}

		// テクスチャの有無でシェーダーを使い分ける
		if (texture != nullptr)
		{
			m_Shader.SetGPU();
		}
		else
		{
			m_UntexturedShader.SetGPU();
		}
		// テクスチャがないときは null を送って、前のメッシュのテクスチャが残らないようにする
		deviceContext->PSSetShaderResources(0, 1, &texture);

		deviceContext->DrawIndexed(
			static_cast<UINT>(mesh.indices.size()),
			0,
			0);
	}
}
