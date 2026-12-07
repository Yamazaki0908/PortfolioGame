#include "Renderer.h"
#include "Camera.h"
#include "Application.h"

using namespace DirectX::SimpleMath;

//=======================================
//初期化処理
//=======================================
void Camera::Init()
{
	m_Position = Vector3(0.0f, 10.0f, -50.0f);
	m_Target = Vector3(0.0f, 0.0f, 0.0f);
}


//=======================================
//更新処理
//=======================================
void Camera::Update()
{

}

Vector3 Camera::GetPosition() const
{
	return m_Position;
}

Vector3 Camera::GetForward() const
{
	Vector3 forward = m_Target - m_Position;
	if (forward.LengthSquared() <= 0.000001f)
	{
		return Vector3(0.0f, 0.0f, 1.0f);
	}

	forward.Normalize();
	return forward;
}

void Camera::SetPose(const Vector3& position, const Vector3& target)
{
	if ((target - position).LengthSquared() <= 0.000001f)
	{
		return;
	}

	m_Position = position;
	m_Target = target;
}

//=======================================
//描画処理
//=======================================
void Camera::SetCamera()
{
	// ビュー変換後列作成
	Vector3 up = Vector3(0.0f, 1.0f, 0.0f);
	m_ViewMatrix = DirectX::XMMatrixLookAtLH(m_Position, m_Target, up); //左手系

	Renderer::SetViewMatrix(&m_ViewMatrix);

	//プロジェクション行列の生成
	constexpr float fieldOfView = DirectX::XMConvertToRadians(60.0f);    // 視野角(三人称カメラで周りが見えるように 45 から広げた)
	
	float aspectRatio = static_cast<float>(Application::GetWidth()) / static_cast<float>(Application::GetHeight());	// アスペクト比	
	float nearPlane = 0.1f;       // ニアクリップ(三人称カメラはプレイヤーや壁に近づくので小さめにする)
	float farPlane = 1000.0f;      // ファークリップ

	//プロジェクション行列の生成
	Matrix projectionMatrix;
	projectionMatrix =  DirectX::XMMatrixPerspectiveFovLH( fieldOfView,  aspectRatio,  nearPlane,  farPlane);	//左手系

	m_ProjectionMatrix = projectionMatrix;
	Renderer::SetProjectionMatrix(&projectionMatrix);
}


//=======================================
//終了処理
//=======================================
void Camera::Uninit()
{

}

