#include "CharacterBody.h"

#include <cmath>
#include <utility>

#include "Camera.h"
#include "Renderer.h"

using DirectX::SimpleMath::Color;
using DirectX::SimpleMath::Matrix;
using DirectX::SimpleMath::Vector2;
using DirectX::SimpleMath::Vector3;

namespace
{
	constexpr float kPi = 3.14159265359f;
	// メッシュは「半径 0.25、高さ 1」で作り、描くときに実際の半径と身長に合わせて拡大する
	constexpr float kMeshRadius = 0.25f;
	constexpr int kSegments = 16;       // 横の分割数
	constexpr int kCapRings = 4;        // 半球の縦の分割数
}

CharacterBody::CharacterBody(PoseProvider provider, SceneLighting* lighting,
	const Color& bodyColor, const Color& faceColor, FaceStyle face)
	: m_Provider(std::move(provider)), m_Lighting(lighting),
	m_BodyColor(bodyColor), m_FaceColor(faceColor), m_Face(face)
{
}

void CharacterBody::AddTriangle(unsigned int a, unsigned int b, unsigned int c, const Vector3& outward)
{
	// 裏面は描かない設定なので、外から見て表になる順番にそろえる(BoxObject と同じ考え方)
	const Vector3 normal = (m_Vertices[b].position - m_Vertices[a].position).Cross(
		m_Vertices[c].position - m_Vertices[a].position);
	if (normal.Dot(outward) >= 0.0f)
	{
		m_Indices.insert(m_Indices.end(), { a, b, c });
	}
	else
	{
		m_Indices.insert(m_Indices.end(), { a, c, b });
	}
}

void CharacterBody::BuildCapsule(const Color& color)
{
	// 下の半球の中心と上の半球の中心(高さ 1 のカプセル)
	const float bottomCenter = kMeshRadius;
	const float topCenter = 1.0f - kMeshRadius;

	// 下から上へ「輪」を積み重ねる。各輪は同じ数(kSegments + 1)の頂点を持つ。
	// 角度 phi: -90 度(真下)〜 +90 度(真上)。0 度付近は円柱の部分。
	struct Ring { float y; float radius; float normalY; float normalXZ; };
	std::vector<Ring> rings;
	for (int i = 0; i <= kCapRings; ++i) // 下の半球(真下から赤道まで)
	{
		const float phi = -kPi * 0.5f + (kPi * 0.5f) * i / kCapRings;
		rings.push_back({ bottomCenter + std::sin(phi) * kMeshRadius, std::cos(phi) * kMeshRadius,
			std::sin(phi), std::cos(phi) });
	}
	for (int i = 0; i <= kCapRings; ++i) // 上の半球(赤道から真上まで)
	{
		const float phi = (kPi * 0.5f) * i / kCapRings;
		rings.push_back({ topCenter + std::sin(phi) * kMeshRadius, std::cos(phi) * kMeshRadius,
			std::sin(phi), std::cos(phi) });
	}

	const unsigned int base = static_cast<unsigned int>(m_Vertices.size());
	for (const Ring& ring : rings)
	{
		for (int s = 0; s <= kSegments; ++s)
		{
			const float theta = 2.0f * kPi * s / kSegments;
			const Vector3 around(std::sin(theta), 0.0f, std::cos(theta));
			VERTEX_3D vertex{};
			vertex.position = around * ring.radius + Vector3(0.0f, ring.y, 0.0f);
			vertex.normal = around * ring.normalXZ + Vector3(0.0f, ring.normalY, 0.0f);
			vertex.normal.Normalize();
			vertex.color = color;
			vertex.uv = Vector2(0.0f, 0.0f);
			m_Vertices.push_back(vertex);
		}
	}

	// となり合う 2 つの輪の間を、四角形(三角形 2 つ)でつなぐ
	const unsigned int stride = kSegments + 1;
	for (unsigned int r = 0; r + 1 < rings.size(); ++r)
	{
		for (unsigned int s = 0; s < static_cast<unsigned int>(kSegments); ++s)
		{
			const unsigned int a = base + r * stride + s;
			const unsigned int b = a + 1;
			const unsigned int c = a + stride;
			const unsigned int d = c + 1;
			// 外向き = 四角形の中心での法線(頂点の法線の平均)
			const Vector3 outward = m_Vertices[a].normal + m_Vertices[b].normal +
				m_Vertices[c].normal + m_Vertices[d].normal;
			AddTriangle(a, b, d, outward);
			AddTriangle(a, d, c, outward);
		}
	}
}

void CharacterBody::AddFaceBox(const Vector3& min, const Vector3& max, const Color& color)
{
	// 6 面の小さな箱(面ごとに 4 頂点。BoxObject と同じ作り方)
	const Vector3 center = (min + max) * 0.5f;
	const Vector3 extents = (max - min) * 0.5f;
	const Vector3 normals[6] =
	{
		Vector3(1, 0, 0), Vector3(-1, 0, 0), Vector3(0, 1, 0),
		Vector3(0, -1, 0), Vector3(0, 0, 1), Vector3(0, 0, -1),
	};
	for (const Vector3& normal : normals)
	{
		// 面の上で直角な 2 本の向き
		const Vector3 u = std::fabs(normal.y) > 0.5f ? Vector3(1, 0, 0) : Vector3(0, 1, 0);
		const Vector3 v = normal.Cross(u);
		const Vector3 faceCenter = center + normal * std::fabs(normal.Dot(extents));
		const Vector3 du = u * std::fabs(u.Dot(extents));
		const Vector3 dv = v * std::fabs(v.Dot(extents));
		const Vector3 corners[4] = { faceCenter - du - dv, faceCenter + du - dv, faceCenter + du + dv, faceCenter - du + dv };

		const unsigned int base = static_cast<unsigned int>(m_Vertices.size());
		for (const Vector3& corner : corners)
		{
			VERTEX_3D vertex{};
			vertex.position = corner;
			vertex.normal = normal;
			vertex.color = color;
			vertex.uv = Vector2(0.0f, 0.0f);
			m_Vertices.push_back(vertex);
		}
		AddTriangle(base, base + 1, base + 2, normal);
		AddTriangle(base, base + 2, base + 3, normal);
	}
}

void CharacterBody::Init()
{
	if (m_Ready)
	{
		return;
	}

	m_Vertices.clear();
	m_Indices.clear();
	BuildCapsule(m_BodyColor);

	// 顔の目印は、体の前(+z)に少しはみ出すように置く(メッシュの大きさ: 半径 0.25、高さ 1)
	if (m_Face == FaceStyle::Eyes)
	{
		AddFaceBox(Vector3(-0.11f, 0.80f, 0.20f), Vector3(-0.04f, 0.84f, 0.27f), m_FaceColor);
		AddFaceBox(Vector3(0.04f, 0.80f, 0.20f), Vector3(0.11f, 0.84f, 0.27f), m_FaceColor);
	}
	else
	{
		AddFaceBox(Vector3(-0.15f, 0.78f, 0.19f), Vector3(0.15f, 0.84f, 0.27f), m_FaceColor);
	}

	m_VertexBuffer.Create(m_Vertices);
	m_IndexBuffer.Create(m_Indices);
	m_Shader.Create("shader/staticModelVS.hlsl", "shader/litColorPS.hlsl");
	m_Ready = true;
}

void CharacterBody::Draw(Camera* camera)
{
	if (!m_Ready || !m_Provider || camera == nullptr ||
		m_Lighting == nullptr || !m_Lighting->Bind())
	{
		return;
	}

	const Pose pose = m_Provider();
	if (!pose.visible)
	{
		return;
	}

	camera->SetCamera();

	// メッシュ(半径 0.25、高さ 1)を、実際の半径と身長に合わせて拡大し、向きと位置を合わせる。
	// しゃがむと高さだけが縮むので、体が少しつぶれた形になる。
	// 後ろへ倒れているとき(tilt)は、足元を軸に後ろへ回す。寝ころぶほど、体の半径の分だけ持ち上げて
	// 床に埋まらないようにする(X 軸のまわりに + へ回すと頭が前へ行くので、後ろへは - で回す)
	const float widthScale = pose.radius / kMeshRadius;
	const Vector3 lift(0.0f, pose.radius * std::fabs(std::sin(pose.tilt)), 0.0f);
	Matrix world = Matrix::CreateScale(widthScale, pose.height, widthScale) *
		Matrix::CreateRotationX(-pose.tilt) *
		Matrix::CreateRotationY(pose.yaw) *
		Matrix::CreateTranslation(pose.feet + lift);
	Renderer::SetWorldMatrix(&world);

	Renderer::SetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
	m_Shader.SetGPU();
	m_VertexBuffer.SetGPU();
	m_IndexBuffer.SetGPU();
	Renderer::DrawIndexed(static_cast<UINT>(m_Indices.size()), 0, 0);
}
