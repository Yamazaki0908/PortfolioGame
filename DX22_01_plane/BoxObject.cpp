#include "BoxObject.h"

#include <cmath>
#include <cstdio>
#include <map>

#include "Camera.h"
#include "Renderer.h"

using DirectX::SimpleMath::Color;
using DirectX::SimpleMath::Matrix;
using DirectX::SimpleMath::Vector2;
using DirectX::SimpleMath::Vector3;

namespace
{
	// 同じ画像は 1 回だけ読み込み、箱どうしで共有する。
	// weak_ptr で覚えておくので、全部の箱が手放せば(Uninit)画像も解放される。
	std::shared_ptr<Texture> LoadSharedTexture(const std::wstring& path)
	{
		static std::map<std::wstring, std::weak_ptr<Texture>> cache;
		if (std::shared_ptr<Texture> cached = cache[path].lock())
		{
			return cached;
		}
		std::shared_ptr<Texture> texture;
		// 何回も繰り返して貼るので、遠くで模様がチラつかないようにミップマップも作る
		if (FAILED(Renderer::CreateTextureFromFile(path.c_str(), texture, true)))
		{
			std::printf("Box texture load failed: %ls (using plain color)\n", path.c_str());
			return nullptr;
		}
		cache[path] = texture;
		return texture;
	}
}

BoxObject::BoxObject(const AABB& bounds, const Color& color,
	SceneLighting* lighting, CollisionWorld* collision, BoxTexture texture)
	: m_Color(color), m_Lighting(lighting), m_TextureDesc(std::move(texture))
{
	if (m_TextureDesc.tileSize <= 0.0f)
	{
		m_TextureDesc.tileSize = 1.0f;
	}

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

	// テクスチャが読めたら「テクスチャ × tint」、読めなければ今まで通りの色で描く
	if (!m_TextureDesc.path.empty())
	{
		m_Texture = LoadSharedTexture(m_TextureDesc.path);
	}
	const Color vertexColor = m_Texture ? m_TextureDesc.tint : m_Color;
	const float tileSize = m_TextureDesc.tileSize;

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

		// UV はワールド座標を面の横(u)・縦(v)の向きに測ったもの ÷ tileSize。
		// 外から見て左右が逆に映る面(u × v が法線と逆向き)は、u を反転して文字や木目が裏返らないようにする。
		// 画像は下に行くほど v が大きいので、v は上向きを負にする(壁の模様が上下逆さにならない)。
		const float uSign = face.u.Cross(face.v).Dot(face.normal) < 0.0f ? -1.0f : 1.0f;
		const unsigned int base = static_cast<unsigned int>(m_Vertices.size());
		for (const Vector3& corner : corners)
		{
			VERTEX_3D vertex{};
			vertex.position = corner;
			vertex.normal = face.normal;
			vertex.color = vertexColor;
			vertex.uv = Vector2(uSign * corner.Dot(face.u), -corner.Dot(face.v)) / tileSize;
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
	// 頂点シェーダーはモデルと共通。ピクセルシェーダーは、
	// テクスチャがあれば「テクスチャ × 頂点の色」、なければ頂点の色にライトを掛けるもの
	m_Shader.Create("shader/staticModelVS.hlsl",
		m_Texture ? "shader/staticModelPS.hlsl" : "shader/litColorPS.hlsl");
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

	// 頂点はもうワールド座標で作ってあるので、ワールド行列はふつう「何もしない」単位行列。
	// 動かす箱(SetWorldMatrix)だけ、その行列で動かす
	Matrix worldMatrix = m_World;
	Renderer::SetWorldMatrix(&worldMatrix);

	Renderer::SetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
	m_Shader.SetGPU();
	if (m_Texture)
	{
		Renderer::SetTexture(m_Texture.get());
	}
	m_VertexBuffer.SetGPU();
	m_IndexBuffer.SetGPU();
	Renderer::DrawIndexed(static_cast<UINT>(m_Indices.size()), 0, 0);
}
