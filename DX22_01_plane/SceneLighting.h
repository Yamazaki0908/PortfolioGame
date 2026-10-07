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
