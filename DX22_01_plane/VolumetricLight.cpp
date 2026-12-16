#include "VolumetricLight.h"

#include <algorithm>

#include "Camera.h"
#include "SceneLighting.h"

using DirectX::SimpleMath::Matrix;
using DirectX::SimpleMath::Vector3;

bool VolumetricLight::Init()
{
	// 頂点バッファを使わないので、頂点の並び(インプットレイアウト)は空
	if (FAILED(Renderer::CreateVertexShader(m_VertexShader, nullptr, 0, "shader/fullscreenVS.hlsl")))
	{
		return false;
	}
	return SUCCEEDED(Renderer::CreatePixelShader(m_PixelShader, "shader/volumetricLightPS.hlsl"));
}

void VolumetricLight::Draw(Camera& camera, const SceneLighting& lighting)
{
	if (!m_Settings.enabled || !lighting.IsFlashEnabled() || !m_VertexShader.IsValid() || !m_PixelShader.IsValid())
	{
		return;
	}

	// ---- 1. シェーダーに渡す値 ----
	camera.SetCamera(); // ビュー行列・プロジェクション行列を今のカメラの位置で作り直す
	const Matrix& view = camera.GetViewMatrix();
	const Matrix& projection = camera.GetProjectionMatrix();
	const Vector3 cameraPosition = camera.GetPosition();
	Constants constants{};
	// 画面の座標(-1〜1)と深度 → ワールド座標。ビュー × プロジェクションの逆行列。
	// ほかの行列と同じく、シェーダーの mul の向きに合わせて転置して送る
	constants.invViewProjection = (view * projection).Invert().Transpose();
	constants.cameraPosition = DirectX::XMFLOAT4(cameraPosition.x, cameraPosition.y, cameraPosition.z, 1.0f);
	constants.params = DirectX::XMFLOAT4(m_Settings.density, m_Settings.intensity,
		(std::clamp)(m_Settings.forwardScatter, 0.0f, 0.95f), static_cast<float>((std::max)(m_Settings.steps, 1)));
	m_Time += 1.0f / 60.0f; // ゲームは 1/60 秒ずつ進むので、描くたびに足す(大きくなりすぎたら戻す)
	if (m_Time > 10000.0f)
	{
		m_Time = 0.0f;
	}
	constants.params2 = DirectX::XMFLOAT4(m_Settings.maxDistance, (std::max)(m_Settings.falloffDistance, 0.01f),
		m_Settings.beamSharpness, m_Time);
	constants.params3 = DirectX::XMFLOAT4(m_Settings.dustAmount, m_Settings.dustScale,
		m_Settings.dustDetailScale, m_Settings.dustSpeed);

	// ---- 2. 深度バッファを「読む用」にして、画面全体に加算で描く ----
	Renderer::BeginDepthRead();
	Renderer::SetShaders(&m_VertexShader, &m_PixelShader);
	Renderer::SetBlendState(BS_ADDITIVE);
	Renderer::SetDepthTest(false); // 画面全体に重ねる(壁で止めるのはシェーダーが深度を見て行う)
	Renderer::SetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
	Renderer::SetTexture(Renderer::GetDepthTexture());
	lighting.Bind();                                             // b0: 懐中電灯の位置・向き・色
	Renderer::SetPSConstants(1, &constants, sizeof(constants));  // b1: 光の筋の設定
	Renderer::Draw(3);

	// ---- 3. 元に戻す ----
	Renderer::SetDepthTest(true);
	Renderer::SetBlendState(BS_ALPHABLEND);
	Renderer::SetTexture(nullptr);
	Renderer::EndDepthRead();
}
