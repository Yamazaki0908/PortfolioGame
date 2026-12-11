#include "HolsterProp.h"

#include "Camera.h"
#include "Renderer.h"

using DirectX::SimpleMath::Color;
using DirectX::SimpleMath::Matrix;
using DirectX::SimpleMath::Vector2;
using DirectX::SimpleMath::Vector3;

namespace
{
	const Color kShellColor(0.07f, 0.07f, 0.075f, 1.0f); // 筒: 黒い樹脂
	const Color kPlateColor(0.10f, 0.10f, 0.09f, 1.0f);  // 板と吊りひも: 黒いナイロン
	const Color kStrapColor(0.12f, 0.12f, 0.10f, 1.0f);  // 太ももに巻くベルト
}

HolsterProp::HolsterProp(SceneLighting* lighting)
	: m_Lighting(lighting)
{
}

void HolsterProp::AddBox(const Vector3& minimum, const Vector3& maximum, const Color& color)
{
	// 面ごとに 4 つの頂点(法線を面の向きにそろえる)。外から見て表になる順番で並べる
	auto addFace = [&](const Vector3& normal, const Vector3 corners[4])
	{
		const unsigned int base = static_cast<unsigned int>(m_Vertices.size());
		for (int i = 0; i < 4; ++i)
		{
			VERTEX_3D vertex{};
			vertex.position = corners[i];
			vertex.normal = normal;
			vertex.color = color;
			vertex.uv = Vector2(0.0f, 0.0f);
			m_Vertices.push_back(vertex);
		}
		// 裏面は描かれないので、法線の向きから見て表になる順番を選ぶ
		const Vector3 cross = (corners[1] - corners[0]).Cross(corners[2] - corners[0]);
		if (cross.Dot(normal) >= 0.0f)
		{
			m_Indices.insert(m_Indices.end(), { base, base + 1, base + 2, base, base + 2, base + 3 });
		}
		else
		{
			m_Indices.insert(m_Indices.end(), { base, base + 2, base + 1, base, base + 3, base + 2 });
		}
	};
	const Vector3& a = minimum;
	const Vector3& b = maximum;
	const Vector3 xMin[4] = { { a.x, a.y, a.z }, { a.x, b.y, a.z }, { a.x, b.y, b.z }, { a.x, a.y, b.z } };
	const Vector3 xMax[4] = { { b.x, a.y, a.z }, { b.x, b.y, a.z }, { b.x, b.y, b.z }, { b.x, a.y, b.z } };
	const Vector3 yMin[4] = { { a.x, a.y, a.z }, { b.x, a.y, a.z }, { b.x, a.y, b.z }, { a.x, a.y, b.z } };
	const Vector3 yMax[4] = { { a.x, b.y, a.z }, { b.x, b.y, a.z }, { b.x, b.y, b.z }, { a.x, b.y, b.z } };
	const Vector3 zMin[4] = { { a.x, a.y, a.z }, { b.x, a.y, a.z }, { b.x, b.y, a.z }, { a.x, b.y, a.z } };
	const Vector3 zMax[4] = { { a.x, a.y, b.z }, { b.x, a.y, b.z }, { b.x, b.y, b.z }, { a.x, b.y, b.z } };
	addFace(Vector3(-1.0f, 0.0f, 0.0f), xMin);
	addFace(Vector3(1.0f, 0.0f, 0.0f), xMax);
	addFace(Vector3(0.0f, -1.0f, 0.0f), yMin);
	addFace(Vector3(0.0f, 1.0f, 0.0f), yMax);
	addFace(Vector3(0.0f, 0.0f, -1.0f), zMin);
	addFace(Vector3(0.0f, 0.0f, 1.0f), zMax);
}

void HolsterProp::Init()
{
	if (m_Ready)
	{
		return;
	}

	// 形(銃の座標。原点 = 握る所、+Z = 銃口、+Y = 銃の上、-X = 太ももの側。単位 cm)。
	// 銃は全長 20cm、銃口は握る所から上へ 3cm・前へ 16cm(Gun::Settings::muzzleOffset)
	//   筒   : スライド(y 1〜5)と引き金の囲い(y -2〜1)を包む。握る所の少し先から銃口の先まで
	//   板   : 筒の太もも側に付いた平たい板。握る所より上(ベルトの方、-Z)まで伸びる
	//   ひも : 板の上の端から、ベルトへ向かう吊りひも
	//   ベルト: 太ももに巻くベルト(板から太ももの内側へ回り込む 2 本)
	AddBox(Vector3(-2.1f, -2.8f, 0.8f), Vector3(2.1f, 5.8f, 18.5f), kShellColor);
	AddBox(Vector3(-2.7f, -4.0f, -7.0f), Vector3(-2.1f, 7.0f, 19.0f), kPlateColor);
	AddBox(Vector3(-2.6f, 0.5f, -19.0f), Vector3(-2.2f, 3.0f, -7.0f), kPlateColor);
	for (const float z : { 5.0f, 14.0f })
	{
		AddBox(Vector3(-9.0f, -5.5f, z), Vector3(-2.7f, -4.0f, z + 2.5f), kStrapColor);
		AddBox(Vector3(-9.0f, 7.0f, z), Vector3(-2.7f, 8.5f, z + 2.5f), kStrapColor);
	}

	m_VertexBuffer.Create(m_Vertices);
	m_IndexBuffer.Create(m_Indices);
	m_Shader.Create("shader/staticModelVS.hlsl", "shader/litColorPS.hlsl");
	m_Ready = true;
}

void HolsterProp::Draw(Camera* camera)
{
	if (!m_Ready || !m_Visible || camera == nullptr ||
		m_Lighting == nullptr || !m_Lighting->Bind())
	{
		return;
	}

	camera->SetCamera();
	Matrix world = m_World;
	Renderer::SetWorldMatrix(&world);
	Renderer::SetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
	m_Shader.SetGPU();
	m_VertexBuffer.SetGPU();
	m_IndexBuffer.SetGPU();
	Renderer::DrawIndexed(static_cast<UINT>(m_Indices.size()), 0, 0);
}
