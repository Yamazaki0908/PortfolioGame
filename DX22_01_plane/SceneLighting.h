#pragma once

#include <DirectXMath.h>
#include <SimpleMath.h>
#include <d3d11.h>
#include <wrl/client.h>

// One set of lights is shared by every object in the current scene.
class SceneLighting
{
public:
	bool Init();
	void Uninit();
	bool Bind() const;

	void SetLight(
		const DirectX::SimpleMath::Vector3& direction,
		const DirectX::SimpleMath::Vector3& color,
		float ambient);
	void SetFlashPosition(const DirectX::SimpleMath::Vector3& position);
	void SetFlashDirection(const DirectX::SimpleMath::Vector3& direction);
	void SetFlashRange(float range);
	void SetFlashConeAngles(float innerDegrees, float outerDegrees);
	void SetFlashEnabled(bool enabled);

	// ---- CPU 側の明るさ計算(敵の知覚で使う) ----
	// シェーダー(shader/modelLighting.hlsli の GetModelBrightness)と同じ式で、
	// position がどれくらい明るいかを返す(RGB を輝度 1 つにまとめた値)。
	// 画面で暗く見える場所は、判定でもちゃんと暗くなる。
	// キャラクターの体は丸く、どこかの面は光の方を向いているので、
	// シェーダーにある「面の向き」の項は 1(真正面から当たっている)として計算する。
	// ライトを増やしたら(12/3 からの作業)、ここにも同じように足していく。
	float SampleBrightness(const DirectX::SimpleMath::Vector3& position) const;

	// 懐中電灯の光が point にどれだけ届いているか(0〜1)。
	// 円錐の内側ほど、ライトに近いほど 1 に近い。シェーダーの cone * rangeFactor と同じ。
	float SampleFlashCone(const DirectX::SimpleMath::Vector3& point) const;

	bool IsFlashEnabled() const;

private:
	struct alignas(16) LightData
	{
		DirectX::XMFLOAT4 direction{ 1.0f, -1.0f, 0.0f, 0.0f };
		DirectX::XMFLOAT4 color{ 0.12f, 0.12f, 0.12f, 0.0f };
		DirectX::XMFLOAT4 ambient{ 0.04f, 0.04f, 0.04f, 0.0f };
		DirectX::XMFLOAT4 flashPosition{ 0.0f, 6.0f, -10.0f, 0.0f };
		DirectX::XMFLOAT4 flashDirection{ 0.0f, -0.1f, 1.0f, 0.0f };
		DirectX::XMFLOAT4 flashColor{ 2.0f, 1.9f, 1.6f, 0.0f };
		// x = range, y = outer cone cosine, z = inner cone cosine
		DirectX::XMFLOAT4 flashParams{ 80.0f, 0.75f, 0.93f, 0.0f };
	};

	static_assert(sizeof(LightData) % 16 == 0,
		"D3D11 constant buffers require 16-byte alignment");

	LightData m_Data;
	Microsoft::WRL::ComPtr<ID3D11Buffer> m_Buffer;
};
