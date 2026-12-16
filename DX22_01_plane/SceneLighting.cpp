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

	// 光の模様(シェーダーの FlashProfile と同じ式)。
	// r = 光の中心からの離れ具合(0 = 真ん中、1 = 外側の角度)。ムラは敵の判定には要らないので入れない
	float FlashProfile(float r, const DirectX::XMFLOAT4& shape, const DirectX::XMFLOAT4& shape2)
	{
		const float a = r / (std::max)(shape.x, 0.001f);
		const float core = std::exp(-a * a);                          // 明るい芯
		const float t = (r - shape.y) / (std::max)(shape.z, 0.001f);
		const float ring = std::exp(-t * t) * shape2.x;               // 反射板の輪
		const float spill = shape.w * (1.0f - SmoothStep(0.0f, 1.0f, r)); // うすい広がり
		const float edge = 1.0f - SmoothStep(0.85f, 1.0f, r);         // 外側の角度で 0
		return std::clamp(core + ring + spill, 0.0f, 1.0f) * edge;
	}
}

// 光の向きと point の向きから、光の模様の明るさ(0〜1)を出す。distanceToLight も返す
float SceneLighting::FlashShapeAt(const Vector3& point, float& distanceToLight) const
{
	const Vector3 flashPosition(m_Data.flashPosition.x, m_Data.flashPosition.y, m_Data.flashPosition.z);
	Vector3 flashDirection(m_Data.flashDirection.x, m_Data.flashDirection.y, m_Data.flashDirection.z);
	flashDirection.Normalize();

	const Vector3 fromLight = point - flashPosition;
	distanceToLight = fromLight.Length();
	const Vector3 lightToSurface = fromLight / (std::max)(distanceToLight, 0.001f);

	const float cosA = lightToSurface.Dot(flashDirection);
	if (cosA <= 0.0f)
	{
		return 0.0f; // ライトの後ろ
	}
	// 角度の tan を外側の角度の tan で割って、0(真ん中)〜1(外側の角度)にする
	const float tanA = std::sqrt((std::max)(1.0f - cosA * cosA, 0.0f)) / cosA;
	const float r = tanA / (std::max)(m_Data.flashParams.w, 0.001f);
	if (r >= 1.0f)
	{
		return 0.0f;
	}
	return FlashProfile(r, m_Data.flashShape, m_Data.flashShape2);
}

float SceneLighting::SampleFlashCone(const Vector3& point) const
{
	// シェーダーの GetModelBrightness(FlashCone × FlashAttenuation)と同じ式
	float distanceToLight = 0.0f;
	const float cone = FlashShapeAt(point, distanceToLight);
	if (cone <= 0.0f)
	{
		return 0.0f;
	}
	// 距離の 2 乗で弱まる。届く距離(flashParams.x)でなめらかに 0
	const float x = distanceToLight / (std::max)(m_Data.flashParams.x, 0.001f);
	float window = 1.0f - x * x * x * x;
	window = window < 0.0f ? 0.0f : window;
	const float d = distanceToLight / (std::max)(m_Data.flashShape2.z, 0.01f);
	return cone * window * window / (1.0f + d * d);
}

float SceneLighting::SampleFlashBeam(const Vector3& point) const
{
	// 光の模様を入れる前と同じ式(外側の角度〜内側の角度でなめらかに、届く距離までまっすぐ弱まる)。
	// 敵のまぶしさの判定の強さを、見た目の調整で変えないため
	const Vector3 flashPosition(m_Data.flashPosition.x, m_Data.flashPosition.y, m_Data.flashPosition.z);
	Vector3 flashDirection(m_Data.flashDirection.x, m_Data.flashDirection.y, m_Data.flashDirection.z);
	flashDirection.Normalize();
	const Vector3 fromLight = point - flashPosition;
	const float distanceToLight = fromLight.Length();
	const Vector3 lightToSurface = fromLight / (std::max)(distanceToLight, 0.001f);
	const float cone = SmoothStep(m_Data.flashParams.y, m_Data.flashParams.z, lightToSurface.Dot(flashDirection));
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

float SceneLighting::SampleRoomBrightness(const Vector3& position) const
{
	float brightness = Luminance(m_Data.ambient) + Luminance(m_Data.color);
	// 0 番(銃口の光・タイトルのランタン)と、最後(懐中電灯の跳ね返り)は入れず、ステージの明かりだけ
	// (跳ね返りを入れると、自分のライトで「明るい」と判定してライトをしまってしまう)
	for (int i = 1; i <= kMaxRoomLights; ++i)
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
	for (int slot = 1; slot <= kMaxRoomLights; ++slot)
	{
		m_Data.pointColor[slot] = DirectX::XMFLOAT4(0.0f, 0.0f, 0.0f, 0.0f);
	}
}

void SceneLighting::SetBounceLight(const Vector3& position, const Vector3& color, float range)
{
	m_Data.pointPosition[kBounceSlot] = DirectX::XMFLOAT4(position.x, position.y, position.z, range);
	m_Data.pointColor[kBounceSlot] = DirectX::XMFLOAT4(color.x, color.y, color.z, 0.0f);
	m_Data.pointBoundsMin[kBounceSlot].w = 0.0f; // 部屋の箱は使わない
}

void SceneLighting::SetEyePosition(const Vector3& position)
{
	m_Data.eyePosition = DirectX::XMFLOAT4(position.x, position.y, position.z, 1.0f);
}

void SceneLighting::SetSpecular(float shininess, float strength)
{
	m_Data.specularParams.x = (std::max)(shininess, 1.0f);
	m_Data.specularParams.y = (std::max)(strength, 0.0f);
}

void SceneLighting::SetExposure(float exposure)
{
	m_Data.exposureParams.x = (std::max)(exposure, 0.0f);
}

void SceneLighting::SetFlashShape(const DirectX::XMFLOAT4& shape, const DirectX::XMFLOAT4& shape2)
{
	m_Data.flashShape = shape;
	m_Data.flashShape2 = shape2;
}

Vector3 SceneLighting::GetFlashColor() const
{
	return Vector3(m_Data.flashColor.x, m_Data.flashColor.y, m_Data.flashColor.z);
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
	// 光の模様で「中心からどれだけ外れているか」を 0〜1 にするのに使う
	m_Data.flashParams.w =
		std::tan(DirectX::XMConvertToRadians(outerDegrees));
}

void SceneLighting::SetFlashShadow(const DirectX::SimpleMath::Matrix& viewProjection, float normalOffset,
	float nearPlane, float farPlane, float lightSize, float maxRadiusTexels, bool pcss)
{
	// ほかの行列と同じく、シェーダーの mul の向きに合わせて転置して送る
	m_Data.flashViewProjection = viewProjection.Transpose();
	m_Data.shadowParams = DirectX::XMFLOAT4(1.0f, normalOffset, 1.0f / static_cast<float>(Renderer::kShadowMapSize),
		pcss ? 1.0f : 0.0f);
	m_Data.shadowParams2 = DirectX::XMFLOAT4(nearPlane, farPlane, lightSize, maxRadiusTexels);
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
