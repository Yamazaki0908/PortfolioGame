#pragma once

#include	<SimpleMath.h>

//-----------------------------------------------------------------------------
//Cameraクラス
//-----------------------------------------------------------------------------
class Camera {
private:
	DirectX::SimpleMath::Vector3	m_Position = DirectX::SimpleMath::Vector3(0.0f, 0.0f, 0.0f);
	DirectX::SimpleMath::Vector3	m_Rotation = DirectX::SimpleMath::Vector3(0.0f, 0.0f, 0.0f);
	DirectX::SimpleMath::Vector3	m_Scale = DirectX::SimpleMath::Vector3(1.0f, 1.0f, 1.0f);

	DirectX::SimpleMath::Vector3	m_Target{};
	DirectX::SimpleMath::Matrix		m_ViewMatrix{};
	DirectX::SimpleMath::Matrix		m_ProjectionMatrix{};

public:
	void Init();
	void Update();
	DirectX::SimpleMath::Vector3 GetPosition() const;
	DirectX::SimpleMath::Vector3 GetForward() const;
	void SetPose(
		const DirectX::SimpleMath::Vector3& position,
		const DirectX::SimpleMath::Vector3& target);
	void SetCamera();
	// 最後に SetCamera で作ったビュー行列とプロジェクション行列
	// (画面全体に重ねる効果で、画面の点をワールド座標に戻すときに使う)
	const DirectX::SimpleMath::Matrix& GetViewMatrix() const { return m_ViewMatrix; }
	const DirectX::SimpleMath::Matrix& GetProjectionMatrix() const { return m_ProjectionMatrix; }
	void Uninit();
};
