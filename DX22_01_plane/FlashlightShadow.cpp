#include "FlashlightShadow.h"

#include <algorithm>
#include <cmath>

#include "Renderer.h"
#include "Scene.h"
#include "SceneLighting.h"

using DirectX::SimpleMath::Matrix;
using DirectX::SimpleMath::Vector3;

void FlashlightShadow::Render(Scene& scene, Camera& camera, SceneLighting& lighting)
{
	// 懐中電灯が消えているときは影も要らない(影の画像を描かないので、シェーダーにも調べさせない)
	if (!m_Settings.enabled || !lighting.IsFlashEnabled())
	{
		lighting.DisableFlashShadow();
		return;
	}

	// ---- 1. ライトのカメラ ----
	const Vector3 position = lighting.GetFlashPosition();
	const Vector3 direction = lighting.GetFlashDirection();
	// 真上・真下を向いたときは「上」を別の向きにする(向きと上が同じだと行列が作れない)
	const Vector3 up = (std::fabs(direction.y) > 0.99f) ? Vector3(0.0f, 0.0f, 1.0f) : Vector3(0.0f, 1.0f, 0.0f);
	const Matrix view = DirectX::XMMatrixLookAtLH(position, position + direction, up); // 左手系(Camera と同じ)

	// 視野角 = 光の円すいの外側の角度 × 2 + 少しの余裕
	const float outerAngle = std::acos((std::clamp)(lighting.GetFlashOuterCos(), -1.0f, 1.0f));
	const float fov = (std::clamp)(outerAngle * 2.0f + DirectX::XMConvertToRadians(m_Settings.fovMarginDeg),
		DirectX::XMConvertToRadians(10.0f), DirectX::XMConvertToRadians(170.0f));
	const float farPlane = (std::max)((std::min)(m_Settings.farPlane, lighting.GetFlashRange()), m_Settings.nearPlane + 0.1f);
	const Matrix projection = DirectX::XMMatrixPerspectiveFovLH(fov, 1.0f, m_Settings.nearPlane, farPlane);

	// ---- 2. 影の画像に、ライトから見たシーンの深度を描く ----
	Renderer::BeginShadowPass(view, projection);
	scene.Draw(&camera); // 各オブジェクトの Draw はそのまま(行列は Renderer がライトのものにしてくれる)
	Renderer::EndShadowPass();

	// ---- 3. シェーダーに、影の画像の座標へ直す行列を渡す ----
	lighting.SetFlashShadow(view * projection, m_Settings.normalOffset,
		m_Settings.nearPlane, farPlane, m_Settings.lightSize, m_Settings.maxRadiusTexels, m_Settings.pcss);
}
