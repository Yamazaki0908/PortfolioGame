#include "SceneLighting.h"

#include "Renderer.h"

#include <Windows.h>
#include <algorithm>
#include <cmath>

using DirectX::SimpleMath::Vector3;

namespace
{
	// RGB を人の目の感じ方に合わせて 1 つの明るさにまとめる(Rec.709 の係数)
	float Luminance(const DirectX::XMFLOAT4& color)
	{
		return color.x * 0.2126f + color.y * 0.7152f + color.z * 0.0722f;
	}

	// HLSL の smoothstep と同じ: edge0〜edge1 の間をなめらかに 0→1 にする
	float SmoothStep(float edge0, float edge1, float x)
	{
		const float range = edge1 - edge0;
		if (std::fabs(range) < 0.000001f)
		{
			return x >= edge1 ? 1.0f : 0.0f;
		}
		float t = (x - edge0) / range;
		t = t < 0.0f ? 0.0f : (t > 1.0f ? 1.0f : t);
		return t * t * (3.0f - 2.0f * t);
	}
}

float SceneLighting::SampleFlashCone(const Vector3& point) const
{
	// シェーダーの GetModelBrightness と同じ順番で計算している
	const Vector3 flashPosition(m_Data.flashPosition.x, m_Data.flashPosition.y, m_Data.flashPosition.z);
	Vector3 flashDirection(m_Data.flashDirection.x, m_Data.flashDirection.y, m_Data.flashDirection.z);
	flashDirection.Normalize();

	const Vector3 fromLight = point - flashPosition;
	const float distanceToLight = fromLight.Length();
	const Vector3 lightToSurface = fromLight / (std::max)(distanceToLight, 0.001f);

	// 円錐の外側の角度〜内側の角度の間で、なめらかに暗くなる
	const float cone = SmoothStep(
		m_Data.flashParams.y, m_Data.flashParams.z, lightToSurface.Dot(flashDirection));
	// ライトから遠いほど暗くなる(range で 0)
	float rangeFactor = 1.0f - distanceToLight / (std::max)(m_Data.flashParams.x, 0.001f);
	rangeFactor = rangeFactor < 0.0f ? 0.0f : (rangeFactor > 1.0f ? 1.0f : rangeFactor);
	return cone * rangeFactor;
}

float SceneLighting::SampleBrightness(const Vector3& position) const
{
	// 環境光: どこでも同じ明るさ
	float brightness = Luminance(m_Data.ambient);
	// 平行光: 面の向きの項を 1 とするので、色の明るさがそのまま足される
	brightness += Luminance(m_Data.color);
	// 懐中電灯: 円錐と距離で弱まる
	brightness += Luminance(m_Data.flashColor) * SampleFlashCone(position);
	// 点の光: 距離で弱まる。
	// 銃口の光: 撃った瞬間は、暗い所にいても敵から見える。
	// ステージの明かり: 明かりの下に立つと、周りが見える代わりに敵からも見つかりやすい
	for (int i = 0; i < kMaxPointLights; ++i)
	{
		const float pointLuminance = Luminance(m_Data.pointColor[i]);
		if (pointLuminance > 0.0f)
		{
			brightness += pointLuminance * SamplePointReach(i, position);
		}
	}
	return brightness;
}

float SceneLighting::SamplePointReach(int index, const Vector3& point) const
{
	const DirectX::XMFLOAT4& light = m_Data.pointPosition[index];
	float falloff = 1.0f - (point - Vector3(light.x, light.y, light.z)).Length() / (std::max)(light.w, 0.001f);
	falloff = falloff < 0.0f ? 0.0f : (falloff > 1.0f ? 1.0f : falloff);
	float reach = falloff * falloff;

	const DirectX::XMFLOAT4& boxMin = m_Data.pointBoundsMin[index];
	const DirectX::XMFLOAT4& boxMax = m_Data.pointBoundsMax[index];
	if (boxMin.w > 0.5f)
	{
		// 部屋の箱からどれだけはみ出しているか(中なら 0)
		const Vector3 outside(
			(std::max)((std::max)(boxMin.x - point.x, point.x - boxMax.x), 0.0f),
			(std::max)((std::max)(boxMin.y - point.y, point.y - boxMax.y), 0.0f),
			(std::max)((std::max)(boxMin.z - point.z, point.z - boxMax.z), 0.0f));
		float fade = 1.0f - outside.Length() / (std::max)(boxMax.w, 0.001f);
		fade = fade < 0.0f ? 0.0f : (fade > 1.0f ? 1.0f : fade);
		reach *= fade;
	}
	return reach;
}

void SceneLighting::SetPointLight(const Vector3& position, const Vector3& color, float range)
{
	// 0 番。どこまでも届く(部屋の箱を使わない)
	m_Data.pointPosition[0] = DirectX::XMFLOAT4(position.x, position.y, position.z, range);
	m_Data.pointColor[0] = DirectX::XMFLOAT4(color.x, color.y, color.z, 0.0f);
	m_Data.pointBoundsMin[0].w = 0.0f;
}

void SceneLighting::SetRoomLight(int index, const Vector3& position, const Vector3& color, float range,
	const Vector3& roomMin, const Vector3& roomMax, float fadeWidth)
{
	if (index < 0 || index >= kMaxRoomLights)
	{
		return;
	}
	const int slot = index + 1; // 0 番は銃口の光
	m_Data.pointPosition[slot] = DirectX::XMFLOAT4(position.x, position.y, position.z, range);
	m_Data.pointColor[slot] = DirectX::XMFLOAT4(color.x, color.y, color.z, 0.0f);
	m_Data.pointBoundsMin[slot] = DirectX::XMFLOAT4(roomMin.x, roomMin.y, roomMin.z, 1.0f);
	m_Data.pointBoundsMax[slot] = DirectX::XMFLOAT4(roomMax.x, roomMax.y, roomMax.z, fadeWidth);
}

void SceneLighting::ClearRoomLights()
{
	for (int slot = 1; slot < kMaxPointLights; ++slot)
	{
		m_Data.pointColor[slot] = DirectX::XMFLOAT4(0.0f, 0.0f, 0.0f, 0.0f);
	}
}

bool SceneLighting::IsFlashEnabled() const
{
	// SetFlashEnabled(false) は色を 0 にしているので、色で判定する
	return Luminance(m_Data.flashColor) > 0.0f;
}

bool SceneLighting::Init()
{
	// DirectX 12 では定数バッファを前もって作らない。Bind のたびに、そのフレームの一時データ置き場へ値をコピーする
	return true;
}

void SceneLighting::Uninit()
{
}

bool SceneLighting::Bind() const
{
	// CPU の値を GPU に送り、ピクセルシェーダーの 0 番(b0)の定数バッファにする
	Renderer::SetPSConstants(0, &m_Data, sizeof(m_Data));
	return true;
}

void SceneLighting::SetLight(
	const Vector3& direction,
	const Vector3& color,
	float ambient)
{
	// 長さ 0 の向きは意味がないので、そのときは前の向きのままにする
	if (direction.LengthSquared() > 0.000001f)
	{
		m_Data.direction = DirectX::XMFLOAT4(
			direction.x, direction.y, direction.z, 0.0f);
	}
	m_Data.color = DirectX::XMFLOAT4(color.x, color.y, color.z, 0.0f);
	m_Data.ambient = DirectX::XMFLOAT4(ambient, ambient, ambient, 0.0f);
}

void SceneLighting::SetFlashPosition(const Vector3& position)
{
	m_Data.flashPosition = DirectX::XMFLOAT4(
		position.x, position.y, position.z, 0.0f);
}

void SceneLighting::SetFlashDirection(const Vector3& direction)
{
	if (direction.LengthSquared() <= 0.000001f)
	{
		return;
	}
	m_Data.flashDirection = DirectX::XMFLOAT4(
		direction.x, direction.y, direction.z, 0.0f);
}

void SceneLighting::SetFlashRange(float range)
{
	if (range > 0.001f)
	{
		m_Data.flashParams.x = range;
	}
}

void SceneLighting::SetFlashConeAngles(
	float innerDegrees, float outerDegrees)
{
	// 内側 < 外側 < 90 度 でないとおかしな光になるので、そのときは変えない
	if (innerDegrees <= 0.0f ||
		outerDegrees >= 90.0f ||
		innerDegrees >= outerDegrees)
	{
		return;
	}
	// シェーダーでは「光の向きとの内積(= cos)」と比べるので、角度を cos にして送る
	m_Data.flashParams.y =
		std::cos(DirectX::XMConvertToRadians(outerDegrees));
	m_Data.flashParams.z =
		std::cos(DirectX::XMConvertToRadians(innerDegrees));
}

void SceneLighting::SetFlashShadow(const DirectX::SimpleMath::Matrix& viewProjection, float normalOffset)
{
	// ほかの行列と同じく、シェーダーの mul の向きに合わせて転置して送る
	m_Data.flashViewProjection = viewProjection.Transpose();
	m_Data.shadowParams = DirectX::XMFLOAT4(1.0f, normalOffset, 1.0f / static_cast<float>(Renderer::kShadowMapSize), 0.0f);
}

void SceneLighting::DisableFlashShadow()
{
	m_Data.shadowParams.x = 0.0f;
}

Vector3 SceneLighting::GetFlashPosition() const
{
	return Vector3(m_Data.flashPosition.x, m_Data.flashPosition.y, m_Data.flashPosition.z);
}

Vector3 SceneLighting::GetFlashDirection() const
{
	Vector3 direction(m_Data.flashDirection.x, m_Data.flashDirection.y, m_Data.flashDirection.z);
	direction.Normalize();
	return direction;
}

void SceneLighting::SetFlashEnabled(bool enabled)
{
	// 消すときは色を 0(黒)にする。シェーダー側は何も変えずに「光が足されない」状態になる。
	m_Data.flashColor = enabled
		? DirectX::XMFLOAT4(2.0f, 1.9f, 1.6f, 0.0f)
		: DirectX::XMFLOAT4(0.0f, 0.0f, 0.0f, 0.0f);
}

void SceneLighting::SetFlashColor(const Vector3& color)
{
	m_Data.flashColor = DirectX::XMFLOAT4(color.x, color.y, color.z, 0.0f);
}
