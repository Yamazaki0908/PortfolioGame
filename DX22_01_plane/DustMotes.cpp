#include "DustMotes.h"

#include <algorithm>
#include <cmath>

#include "Camera.h"
#include "Collision.h"
#include "SceneLighting.h"

using DirectX::SimpleMath::Color;
using DirectX::SimpleMath::Matrix;
using DirectX::SimpleMath::Vector2;
using DirectX::SimpleMath::Vector3;

namespace
{
	constexpr int kTextureSize = 32;
	constexpr float kTwoPi = 6.2831853f;
	// 粒の明るさがこれより小さいときは描かない(光の外の粒)
	constexpr float kMinBrightness = 0.002f;
	// 光の外にいる、またはライトからこれより離れた粒は置き直す(m)
	constexpr float kRespawnDistance = 6.5f;

	float Luminance(const Vector3& color)
	{
		return color.x * 0.2126f + color.y * 0.7152f + color.z * 0.0722f;
	}

	// 光の向き direction に直角な 2 つの向き(右と上)を作る
	void Basis(const Vector3& direction, Vector3& side, Vector3& up)
	{
		const Vector3 helper = std::fabs(direction.y) < 0.99f ? Vector3(0.0f, 1.0f, 0.0f) : Vector3(1.0f, 0.0f, 0.0f);
		side = helper.Cross(direction);
		side.Normalize();
		up = direction.Cross(side);
	}
}

bool DustMotes::Init()
{
	if (m_Initialized)
	{
		return true;
	}

	// ぼかした丸: 真ん中が明るく、ふちに向かって (1 - 距離)^2 で消える
	std::vector<uint8_t> pixels(kTextureSize * kTextureSize * 4);
	for (int y = 0; y < kTextureSize; ++y)
	{
		for (int x = 0; x < kTextureSize; ++x)
		{
			const float dx = (x + 0.5f) / kTextureSize * 2.0f - 1.0f;
			const float dy = (y + 0.5f) / kTextureSize * 2.0f - 1.0f;
			const float distance = std::sqrt(dx * dx + dy * dy);
			const float falloff = (std::max)(1.0f - distance, 0.0f);
			const uint8_t value = static_cast<uint8_t>(falloff * falloff * 255.0f + 0.5f);
			uint8_t* pixel = &pixels[(y * kTextureSize + x) * 4];
			pixel[0] = value;
			pixel[1] = value;
			pixel[2] = value;
			pixel[3] = value;
		}
	}
	if (!Renderer::CreateTextureRGBA8(kTextureSize, kTextureSize, pixels.data(), false, m_Texture))
	{
		return false;
	}

	// 頂点の色 × 画像。ライトは使わない(明るさは CPU で決めて頂点の色に入れる)
	m_Shader.Create("shader/unlitTextureVS.hlsl", "shader/dustPS.hlsl");
	m_Initialized = true;
	return true;
}

void DustMotes::Spawn(Mote& mote, const SceneLighting& lighting, const CollisionWorld& collision)
{
	mote.alive = false;
	const Vector3 lens = lighting.GetFlashPosition();
	const Vector3 direction = lighting.GetFlashDirection();
	Vector3 side;
	Vector3 up;
	Basis(direction, side, up);
	const float outerCos = (std::clamp)(lighting.GetFlashOuterCos(), 0.05f, 0.9999f);
	const float outerTan = std::sqrt(1.0f - outerCos * outerCos) / outerCos;

	// 3 回まで試し、壁の向こうになったら置かない(次のフレームでまた試す)
	for (int attempt = 0; attempt < 3; ++attempt)
	{
		// 遠くほど円すいが広いので、距離は少し遠めに偏らせる(どの距離でも粒の密度が近くなる)
		const float t = m_Settings.spawnNear +
			(m_Settings.spawnFar - m_Settings.spawnNear) * std::sqrt(Random01());
		// 円の中に均等に置く(半径は √ で)。ふちの暗い所は少なめにする
		const float radius = std::sqrt(Random01()) * t * outerTan * 0.75f;
		const float angle = Random01() * kTwoPi;
		const Vector3 position = lens + direction * t + (side * std::cos(angle) + up * std::sin(angle)) * radius;

		Vector3 toPosition = position - lens;
		const float distance = toPosition.Length();
		toPosition /= (std::max)(distance, 0.001f);
		RaycastHit hit;
		if (collision.Raycast(lens, toPosition, distance, &hit))
		{
			continue; // ライトとの間に壁がある
		}

		mote.position = position;
		const float driftAngle = Random01() * kTwoPi;
		const float driftUp = Random01() * 2.0f - 1.0f;
		mote.velocity = Vector3(std::cos(driftAngle), driftUp * 0.5f, std::sin(driftAngle)) *
			(m_Settings.driftSpeed * (0.3f + 0.7f * Random01()));
		mote.velocity.y -= m_Settings.fallSpeed;
		mote.phase = Random01() * kTwoPi;
		mote.size = m_Settings.sizeMin + (m_Settings.sizeMax - m_Settings.sizeMin) * Random01();
		mote.alive = true;
		return;
	}
}

void DustMotes::Update(const SceneLighting& lighting, const CollisionWorld& collision, float deltaTime)
{
	if (!m_Initialized)
	{
		return;
	}
	m_Time += deltaTime;
	if (m_Time > 10000.0f)
	{
		m_Time = 0.0f;
	}

	const int count = (std::max)(m_Settings.count, 0);
	if (static_cast<int>(m_Motes.size()) != count)
	{
		m_Motes.resize(count);
	}
	if (!m_Settings.enabled || !lighting.IsFlashEnabled())
	{
		// ライトが消えたら粒も消す(次に点けたとき、光の中に置き直す)
		for (Mote& mote : m_Motes)
		{
			mote.alive = false;
		}
		return;
	}

	const Vector3 lens = lighting.GetFlashPosition();
	for (Mote& mote : m_Motes)
	{
		if (mote.alive)
		{
			// ゆっくり漂う + 空気の流れで少しふらつく
			const float wobble = std::sin(m_Time * 0.7f + mote.phase);
			mote.position += (mote.velocity + Vector3(wobble, 0.0f, -wobble) * (m_Settings.driftSpeed * 0.3f)) * deltaTime;
			// 光の外へ出た・離れすぎた粒は置き直す
			if (lighting.SampleFlashCone(mote.position) <= 0.0f ||
				(mote.position - lens).LengthSquared() > kRespawnDistance * kRespawnDistance)
			{
				mote.alive = false;
			}
		}
		if (!mote.alive)
		{
			Spawn(mote, lighting, collision);
		}
	}
}

void DustMotes::Draw(Camera& camera, const SceneLighting& lighting)
{
	if (!m_Initialized || !m_Settings.enabled || !lighting.IsFlashEnabled() || m_Motes.empty())
	{
		return;
	}

	camera.SetCamera();
	const Matrix& view = camera.GetViewMatrix();
	// ビュー行列の列 = カメラの右・上の向き(粒の四角をカメラの方へ向ける)
	const Vector3 right(view._11, view._21, view._31);
	const Vector3 up(view._12, view._22, view._32);
	const float flashLuminance = Luminance(lighting.GetFlashColor());

	m_Vertices.clear();
	for (const Mote& mote : m_Motes)
	{
		if (!mote.alive)
		{
			continue;
		}
		const float twinkle = 1.0f - m_Settings.twinkle * 0.5f * (1.0f + std::sin(m_Time * 3.0f + mote.phase * 5.0f));
		const float brightness = lighting.SampleFlashCone(mote.position) * flashLuminance * m_Settings.brightness * twinkle;
		if (brightness < kMinBrightness)
		{
			continue;
		}

		const Vector3 r = right * mote.size;
		const Vector3 u = up * mote.size;
		const Color color(brightness, brightness * 0.97f, brightness * 0.9f, 1.0f);
		auto vertex = [&color](const Vector3& position, float u, float v)
		{
			VERTEX_3D result{};
			result.position = position;
			result.normal = Vector3(0.0f, 0.0f, 0.0f);
			result.color = color;
			result.uv = Vector2(u, v);
			return result;
		};
		const VERTEX_3D v0 = vertex(mote.position - r + u, 0.0f, 0.0f);
		const VERTEX_3D v1 = vertex(mote.position + r + u, 1.0f, 0.0f);
		const VERTEX_3D v2 = vertex(mote.position - r - u, 0.0f, 1.0f);
		const VERTEX_3D v3 = vertex(mote.position + r - u, 1.0f, 1.0f);
		m_Vertices.push_back(v0);
		m_Vertices.push_back(v1);
		m_Vertices.push_back(v2);
		m_Vertices.push_back(v2);
		m_Vertices.push_back(v1);
		m_Vertices.push_back(v3);
	}
	if (m_Vertices.empty())
	{
		return;
	}

	// 粒の頂点はワールド座標で作っているので、ワールド行列は単位行列
	Matrix world = Matrix::Identity;
	Renderer::SetWorldMatrix(&world);
	m_VertexBuffer.Modify(m_Vertices);
	Renderer::SetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
	Renderer::SetBlendState(BS_ADDITIVE);
	Renderer::SetDepthEnable(false); // 深度は書かない(判定はするので、壁の後ろの粒は隠れる)
	Renderer::SetTexture(m_Texture.get());
	m_Shader.SetGPU();
	m_VertexBuffer.SetGPU();
	Renderer::Draw(static_cast<UINT>(m_Vertices.size()), 0);

	// 元に戻す
	Renderer::SetDepthEnable(true);
	Renderer::SetBlendState(BS_ALPHABLEND);
	Renderer::SetTexture(nullptr);
}
