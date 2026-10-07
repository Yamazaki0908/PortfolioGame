#include "SceneLighting.h"

#include "Renderer.h"

#include <Windows.h>
#include <cmath>

using DirectX::SimpleMath::Vector3;

bool SceneLighting::Init()
{
	if (!Renderer::CreateConstantBuffer(
		sizeof(LightData), m_Buffer.GetAddressOf()))
	{
		OutputDebugStringA("Scene lighting buffer creation failed\n");
		return false;
	}
	return true;
}

void SceneLighting::Uninit()
{
	m_Buffer.Reset();
}

bool SceneLighting::Bind() const
{
	if (!m_Buffer)
	{
		return false;
	}

	ID3D11DeviceContext* context = Renderer::GetDeviceContext();
	context->UpdateSubresource(m_Buffer.Get(), 0, nullptr, &m_Data, 0, 0);
	ID3D11Buffer* buffer = m_Buffer.Get();
	context->PSSetConstantBuffers(0, 1, &buffer);
	return true;
}

void SceneLighting::SetLight(
	const Vector3& direction,
	const Vector3& color,
	float ambient)
{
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
	if (innerDegrees <= 0.0f ||
		outerDegrees >= 90.0f ||
		innerDegrees >= outerDegrees)
	{
		return;
	}
	m_Data.flashParams.y =
		std::cos(DirectX::XMConvertToRadians(outerDegrees));
	m_Data.flashParams.z =
		std::cos(DirectX::XMConvertToRadians(innerDegrees));
}

void SceneLighting::SetFlashEnabled(bool enabled)
{
	m_Data.flashColor = enabled
		? DirectX::XMFLOAT4(2.0f, 1.9f, 1.6f, 0.0f)
		: DirectX::XMFLOAT4(0.0f, 0.0f, 0.0f, 0.0f);
}
