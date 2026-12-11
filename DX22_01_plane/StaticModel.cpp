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

bool StaticModel::GetMaterialLocalBounds(const std::string& materialName, Vector3& outMin, Vector3& outMax) const
{
	bool found = false;
	for (const MeshData& mesh : m_Meshes)
	{
		if (mesh.materialName != materialName)
		{
			continue;
		}
		for (const VERTEX_3D& vertex : mesh.vertices)
		{
			outMin = found ? Vector3::Min(outMin, vertex.position) : vertex.position;
			outMax = found ? Vector3::Max(outMax, vertex.position) : vertex.position;
			found = true;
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
	Renderer::SetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);

	// ふつうのメッシュを先に描く。影の画像に描くときはここまで(ガラスと炎は光を遮らない)
	DrawMeshes(MaterialStyle::Lit);
	if (Renderer::IsInShadowPass())
	{
		return;
	}

	// 半透明・発光のメッシュは、後ろの物を描いた後に重ねる。深度は書かない
	// (書くと、ガラスの奥にある炎が深度の判定で消えてしまう)。判定はするので、手前の物には隠れる
	Renderer::SetDepthEnable(false);
	Renderer::SetBlendState(BS_ALPHABLEND);
	DrawMeshes(MaterialStyle::Glass);
	// 炎は色を足す(加算合成)。ガラス越しでも明るく見える
	const DirectX::XMFLOAT4 tint(m_EmissiveTint.x, m_EmissiveTint.y, m_EmissiveTint.z, 1.0f);
	Renderer::SetPSConstants(1, &tint, sizeof(tint));
	Renderer::SetBlendState(BS_ADDITIVE);
	DrawMeshes(MaterialStyle::Emissive);
	Renderer::SetBlendState(BS_NONE);
	Renderer::SetDepthEnable(true);
}

void StaticModel::DrawMeshes(MaterialStyle style)
{
	// メッシュごとにバッファとテクスチャを切り替えて描く。
	// SetGPU() は Renderer の「今の状態」を書き換えるので const ではない(だから MeshData& で回す)。
	for (MeshData& mesh : m_Meshes)
	{
		if (mesh.style != style)
		{
			continue;
		}
		mesh.vertexBuffer.SetGPU();
		mesh.indexBuffer.SetGPU();

		const Texture* texture = nullptr;
		if (mesh.materialIndex < m_DiffuseTextures.size())
		{
			texture = m_DiffuseTextures[mesh.materialIndex].get();
		}

		// テクスチャの有無でシェーダーを使い分ける(発光は専用のシェーダー)
		if (style == MaterialStyle::Emissive)
		{
			m_EmissiveShader.SetGPU();
		}
		else if (texture != nullptr)
		{
			m_Shader.SetGPU();
		}
		else
		{
			m_UntexturedShader.SetGPU();
		}
		// テクスチャがないときは null を送って、前のメッシュのテクスチャが残らないようにする(白い画像になる)
		Renderer::SetTexture(texture);

		Renderer::DrawIndexed(
			static_cast<UINT>(mesh.indices.size()),
			0,
			0);
	}
}
