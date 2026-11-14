#include "FlashlightProp.h"

#include <algorithm>
#include <cmath>

#include "Camera.h"
#include "Renderer.h"

using DirectX::SimpleMath::Color;
using DirectX::SimpleMath::Matrix;
using DirectX::SimpleMath::Vector2;
using DirectX::SimpleMath::Vector3;

namespace
{
	constexpr float kPi = 3.14159265359f;
	constexpr int kSegments = 16; // 円の分割数

	const Color kBodyColor(0.22f, 0.22f, 0.24f, 1.0f);  // 持ち手: 黒っぽい金属
	const Color kHeadColor(0.30f, 0.30f, 0.32f, 1.0f);  // 頭: 少し明るい金属
	const Color kRubberColor(0.08f, 0.08f, 0.08f, 1.0f); // 滑り止めのゴム
	const Color kLensOnColor(6.0f, 5.6f, 4.6f, 1.0f);   // 点灯中のレンズ(暗くても光って見える)
	const Color kLensOffColor(0.35f, 0.38f, 0.42f, 1.0f); // 消灯中のレンズ(ガラスっぽい色)
}

FlashlightProp::FlashlightProp(SceneLighting* lighting)
	: m_Lighting(lighting)
{
}

void FlashlightProp::AddTriangle(unsigned int a, unsigned int b, unsigned int c,
	const Vector3& outward, std::vector<unsigned int>& indices)
{
	// 外から見て表になる順番にそろえる(裏面は描かれないため)
	const Vector3 normal = (m_Vertices[b].position - m_Vertices[a].position).Cross(
		m_Vertices[c].position - m_Vertices[a].position);
	if (normal.Dot(outward) >= 0.0f)
	{
		indices.insert(indices.end(), { a, b, c });
	}
	else
	{
		indices.insert(indices.end(), { a, c, b });
	}
}

void FlashlightProp::AddCylinder(float r0, float r1, float z0, float z1,
	const Color& color, bool capStart, bool capEnd)
{
	std::vector<unsigned int>& indices = *m_Target;
	auto addVertex = [&](const Vector3& position, const Vector3& normal)
	{
		VERTEX_3D vertex{};
		vertex.position = position;
		vertex.normal = normal;
		vertex.color = color;
		vertex.uv = Vector2(0.0f, 0.0f);
		m_Vertices.push_back(vertex);
		return static_cast<unsigned int>(m_Vertices.size() - 1);
	};

	// 側面: 半径が変わる筒は、法線を少し前後に傾ける(円すい台の面の向き)
	const float slope = (r0 - r1) / (std::max)(z1 - z0, 0.001f);
	for (int s = 0; s < kSegments; ++s)
	{
		const float a0 = 2.0f * kPi * s / kSegments;
		const float a1 = 2.0f * kPi * (s + 1) / kSegments;
		const Vector3 d0(std::cos(a0), std::sin(a0), 0.0f);
		const Vector3 d1(std::cos(a1), std::sin(a1), 0.0f);
		Vector3 n0 = d0 + Vector3(0.0f, 0.0f, slope); n0.Normalize();
		Vector3 n1 = d1 + Vector3(0.0f, 0.0f, slope); n1.Normalize();
		const unsigned int i0 = addVertex(d0 * r0 + Vector3(0, 0, z0), n0);
		const unsigned int i1 = addVertex(d1 * r0 + Vector3(0, 0, z0), n1);
		const unsigned int i2 = addVertex(d1 * r1 + Vector3(0, 0, z1), n1);
		const unsigned int i3 = addVertex(d0 * r1 + Vector3(0, 0, z1), n0);
		const Vector3 outward = d0 + d1;
		AddTriangle(i0, i1, i2, outward, indices);
		AddTriangle(i0, i2, i3, outward, indices);
	}

	// ふた(円盤): 中心と円周を三角形でつなぐ
	auto addCap = [&](float radius, float z, float facing)
	{
		const Vector3 normal(0.0f, 0.0f, facing);
		const unsigned int center = addVertex(Vector3(0, 0, z), normal);
		for (int s = 0; s < kSegments; ++s)
		{
			const float a0 = 2.0f * kPi * s / kSegments;
			const float a1 = 2.0f * kPi * (s + 1) / kSegments;
			const unsigned int i0 = addVertex(Vector3(std::cos(a0) * radius, std::sin(a0) * radius, z), normal);
			const unsigned int i1 = addVertex(Vector3(std::cos(a1) * radius, std::sin(a1) * radius, z), normal);
			AddTriangle(center, i0, i1, normal, indices);
		}
	};
	if (capStart) { addCap(r0, z0, -1.0f); }
	if (capEnd) { addCap(r1, z1, 1.0f); }
}

void FlashlightProp::Init()
{
	if (m_Ready)
	{
		return;
	}

	// 形(単位 cm、+Z が光の向き、原点 = 握る位置):
	//   z -6〜-5 : 後ろのふた(スイッチ)
	//   z -5〜 7 : 持ち手(半径 1.6)。真ん中に滑り止めのゴム
	//   z  7〜10 : 首(1.6 → 2.6 に広がる)
	//   z 10〜15 : ライトの頭(半径 2.6)
	//   z 15.5   : レンズ(頭の縁の少し内側)
	m_Target = &m_BodyIndices;
	AddCylinder(1.2f, 1.6f, -6.0f, -5.0f, kRubberColor, true, false);
	AddCylinder(1.6f, 1.6f, -5.0f, -1.0f, kBodyColor, false, false);
	AddCylinder(1.7f, 1.7f, -1.0f, 3.0f, kRubberColor, false, false);
	AddCylinder(1.6f, 1.6f, 3.0f, 7.0f, kBodyColor, false, false);
	AddCylinder(1.6f, 2.6f, 7.0f, 10.0f, kHeadColor, false, false);
	AddCylinder(2.6f, 2.6f, 10.0f, 15.5f, kHeadColor, false, false);
	AddCylinder(2.6f, 2.3f, 15.5f, 16.0f, kHeadColor, false, false); // 頭の縁

	m_Target = &m_LensOnIndices;
	AddCylinder(2.3f, 2.3f, 15.4f, kLensZ, kLensOnColor, false, true);
	m_Target = &m_LensOffIndices;
	AddCylinder(2.3f, 2.3f, 15.4f, kLensZ, kLensOffColor, false, true);
	m_Target = nullptr;

	m_VertexBuffer.Create(m_Vertices);
	m_BodyBuffer.Create(m_BodyIndices);
	m_LensOnBuffer.Create(m_LensOnIndices);
	m_LensOffBuffer.Create(m_LensOffIndices);
	m_Shader.Create("shader/staticModelVS.hlsl", "shader/litColorPS.hlsl");
	m_Ready = true;
}

Vector3 FlashlightProp::GetLensPosition() const
{
	return Vector3::Transform(Vector3(0.0f, 0.0f, kLensZ + 0.5f), m_World);
}

Vector3 FlashlightProp::GetBeamDirection() const
{
	Vector3 direction = Vector3::TransformNormal(Vector3(0.0f, 0.0f, 1.0f), m_World);
	direction.Normalize();
	return direction;
}

void FlashlightProp::Draw(Camera* camera)
{
	if (!m_Ready || !m_Visible || camera == nullptr ||
		m_Lighting == nullptr || !m_Lighting->Bind())
	{
		return;
	}

	camera->SetCamera();
	Matrix world = m_World;
	Renderer::SetWorldMatrix(&world);

	ID3D11DeviceContext* context = Renderer::GetDeviceContext();
	context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
	m_Shader.SetGPU();
	m_VertexBuffer.SetGPU();

	m_BodyBuffer.SetGPU();
	context->DrawIndexed(static_cast<UINT>(m_BodyIndices.size()), 0, 0);

	// レンズは点灯・消灯で描き分ける
	if (m_LightOn)
	{
		m_LensOnBuffer.SetGPU();
		context->DrawIndexed(static_cast<UINT>(m_LensOnIndices.size()), 0, 0);
	}
	else
	{
		m_LensOffBuffer.SetGPU();
		context->DrawIndexed(static_cast<UINT>(m_LensOffIndices.size()), 0, 0);
	}
}
