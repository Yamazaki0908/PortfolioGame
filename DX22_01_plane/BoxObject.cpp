#include "BoxObject.h"

#include <cmath>

#include "Camera.h"
#include "Renderer.h"

using DirectX::SimpleMath::Color;
using DirectX::SimpleMath::Matrix;
using DirectX::SimpleMath::Vector2;
using DirectX::SimpleMath::Vector3;

BoxObject::BoxObject(const AABB& bounds, const Color& color,
	SceneLighting* lighting, CollisionWorld* collision)
	: m_Color(color), m_Lighting(lighting)
{
	// min と max が逆に渡されても大丈夫なように、軸ごとに小さい方・大きい方へそろえる
	m_Bounds.min = Vector3::Min(bounds.min, bounds.max);
	m_Bounds.max = Vector3::Max(bounds.min, bounds.max);

	// 見た目と同じ箱を当たり判定にも登録する
	if (collision != nullptr)
	{
		m_ColliderIndex = collision->AddBox(m_Bounds);
	}
}

void BoxObject::Init()
{
	if (m_Ready)
	{
		return;
	}

	const Vector3 center = m_Bounds.GetCenter();
	const Vector3 extents = m_Bounds.GetExtents();

	// 面ごとに別々の 4 頂点を持たせる。角の頂点を 3 つの面で共有すると、
	// 法線(面の向き)が混ざってライティングが丸く見えてしまうため。
	// normal = 面の向き、u と v = その面の上で横と縦に伸びる向き
	struct Face { Vector3 normal; Vector3 u; Vector3 v; };
	const Face faces[6] =
	{
		{ Vector3(1, 0, 0), Vector3(0, 0, 1), Vector3(0, 1, 0) },  // +x の面
		{ Vector3(-1, 0, 0), Vector3(0, 0, 1), Vector3(0, 1, 0) }, // -x の面
		{ Vector3(0, 1, 0), Vector3(1, 0, 0), Vector3(0, 0, 1) },  // 上の面
		{ Vector3(0, -1, 0), Vector3(1, 0, 0), Vector3(0, 0, 1) }, // 下の面
		{ Vector3(0, 0, 1), Vector3(1, 0, 0), Vector3(0, 1, 0) },  // +z の面
		{ Vector3(0, 0, -1), Vector3(1, 0, 0), Vector3(0, 1, 0) }, // -z の面
	};

	m_Vertices.clear();
	m_Indices.clear();
	for (const Face& face : faces)
	{
		// 面の中心 = 箱の中心から法線の向きへ、大きさの半分だけ進んだ所
		const Vector3 faceCenter =
			center + face.normal * std::fabs(face.normal.Dot(extents));
		// 面の中心から角までの横・縦の距離
		const Vector3 u = face.u * face.u.Dot(extents);
		const Vector3 v = face.v * face.v.Dot(extents);
		const Vector3 corners[4] =
		{
			faceCenter - u - v,
			faceCenter + u - v,
			faceCenter + u + v,
			faceCenter - u + v,
		};

		const unsigned int base = static_cast<unsigned int>(m_Vertices.size());
		for (const Vector3& corner : corners)
		{
			VERTEX_3D vertex{};
			vertex.position = corner;
			vertex.normal = face.normal;
			vertex.color = m_Color;
			vertex.uv = Vector2(0.0f, 0.0f);
			m_Vertices.push_back(vertex);
		}

		// 裏面は描かない設定(カリング)なので、三角形の頂点の並び順を
		// 外から見て表になるようにしないと面が消える。6 面それぞれ手で並べる代わりに、
		// 外積で今の並びの向きを調べて、逆なら並びを入れ替える。
		const Vector3 winding =
			(corners[1] - corners[0]).Cross(corners[2] - corners[0]);
		if (winding.Dot(face.normal) > 0.0f)
		{
			m_Indices.insert(m_Indices.end(),
				{ base, base + 1, base + 2, base, base + 2, base + 3 });
		}
		else
		{
			m_Indices.insert(m_Indices.end(),
				{ base, base + 2, base + 1, base, base + 3, base + 2 });
		}
	}

	m_VertexBuffer.Create(m_Vertices);
	m_IndexBuffer.Create(m_Indices);
	// 頂点シェーダーはモデルと共通、ピクセルシェーダーは頂点の色にライトを掛けるもの
	m_Shader.Create("shader/staticModelVS.hlsl", "shader/litColorPS.hlsl");
	m_Ready = true;
}

void BoxObject::Draw(Camera* camera)
{
	// ライトの定数バッファを GPU に送れなければ描かない
	if (!m_Ready || !m_Visible || camera == nullptr ||
		m_Lighting == nullptr || !m_Lighting->Bind())
	{
		return;
	}

	camera->SetCamera();

	// 頂点はもうワールド座標で作ってあるので、ワールド行列は「何もしない」単位行列
	Matrix worldMatrix = Matrix::Identity;
	Renderer::SetWorldMatrix(&worldMatrix);

	ID3D11DeviceContext* deviceContext = Renderer::GetDeviceContext();
	deviceContext->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
	m_Shader.SetGPU();
	m_VertexBuffer.SetGPU();
	m_IndexBuffer.SetGPU();
	deviceContext->DrawIndexed(static_cast<UINT>(m_Indices.size()), 0, 0);
}
