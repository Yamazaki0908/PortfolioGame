#include "CameraDirector.h"

#include "Camera.h"
#include "Stage.h"

using DirectX::SimpleMath::Vector3;

void CameraDirector::Reset()
{
	m_Shot = -1;
	m_BasisHeld = false;
}

bool CameraDirector::Update(const Stage& stage, const Vector3& playerPosition)
{
	const std::vector<CameraShot>& shots = stage.GetShots();
	const int next = stage.FindShot(playerPosition, m_Shot);
	if (next < 0 || next >= static_cast<int>(shots.size()))
	{
		return false;
	}

	// 部屋が変わった = カット。最初の 1 回(m_Shot が -1)は引き継ぐ向きがないので数えない。
	const bool cut = next != m_Shot;
	if (cut && m_Shot >= 0)
	{
		// 切り替え前の前方向を、手を離すまで使い続ける
		m_BasisHeld = true;
		++m_CutCount;
	}
	m_Shot = next;

	// カメラの位置は固定。見る点は、決めた点とプレイヤーの間を trackPlayer の割合で取る
	// (少しだけプレイヤーを追うと、広い部屋でも画面から外れにくい)。
	const CameraShot& shot = shots[m_Shot];
	const Vector3 playerFocus = playerPosition + Vector3(0.0f, 1.0f, 0.0f);
	m_Eye = shot.eye;
	m_Target = Vector3::Lerp(shot.target, playerFocus, shot.trackPlayer);

	if (cut && !m_BasisHeld)
	{
		m_MoveBasis = GetCameraForward(); // 最初の 1 回
	}
	return cut;
}

void CameraDirector::Apply(Camera& camera) const
{
	camera.SetPose(m_Eye, m_Target);
}

Vector3 CameraDirector::UpdateMoveBasis(bool hasMoveInput)
{
	if (m_BasisHeld)
	{
		if (hasMoveInput)
		{
			return m_MoveBasis; // まだ押し続けている: 切り替え前の向きのまま
		}
		m_BasisHeld = false;    // 手を離した: ここから新しいカメラの向きに合わせる
	}
	m_MoveBasis = GetCameraForward();
	return m_MoveBasis;
}

Vector3 CameraDirector::GetCameraForward() const
{
	// 上下の成分を消して水平にする(見下ろしていても、奥へまっすぐ進めるように)
	Vector3 forward = m_Target - m_Eye;
	forward.y = 0.0f;
	if (forward.LengthSquared() < 0.000001f)
	{
		return Vector3(0.0f, 0.0f, 1.0f);
	}
	forward.Normalize();
	return forward;
}
