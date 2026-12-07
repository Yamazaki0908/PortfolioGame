#include "ThirdPersonCamera.h"

#include <algorithm>
#include <cmath>

#include "Camera.h"
#include "Collision.h"

using DirectX::SimpleMath::Vector2;
using DirectX::SimpleMath::Vector3;

namespace
{
	constexpr float kPi = 3.14159265359f;
	constexpr float kDegToRad = kPi / 180.0f;
	// 壁よけで寄るときの一番近い距離。壁にぴったり背中を付けたときも壁の中に入らないよう小さめ。
	constexpr float kMinDistance = 0.1f;

	float SmoothFactor(float rate, float deltaTime)
	{
		return 1.0f - std::exp(-rate * deltaTime);
	}

	float WrapAngle(float angle)
	{
		while (angle > kPi) { angle -= 2.0f * kPi; }
		while (angle < -kPi) { angle += 2.0f * kPi; }
		return angle;
	}

	// yaw と pitch から、カメラが見る向き(長さ 1)を作る。pitch が + だと下を向く。
	Vector3 ViewDirection(float yaw, float pitch)
	{
		return Vector3(
			std::sin(yaw) * std::cos(pitch),
			-std::sin(pitch),
			std::cos(yaw) * std::cos(pitch));
	}

	// レイで、from から to までの間にある一番近い壁までの距離を調べる(なければ全体の距離)
	float FreeDistance(const CollisionWorld& world, const Vector3& from, const Vector3& to)
	{
		Vector3 direction = to - from;
		const float length = direction.Length();
		if (length < 0.0001f)
		{
			return 0.0f;
		}
		direction /= length;
		RaycastHit hit;
		if (world.Raycast(from, direction, length, &hit))
		{
			return hit.distance;
		}
		return length;
	}
}

void ThirdPersonCamera::Reset(const Vector3& eyePosition, float playerYaw)
{
	m_Yaw = playerYaw;
	m_Pitch = m_Settings.defaultPitchDeg * kDegToRad;
	m_IdleTime = 0.0f;
	m_Swinging = false;
	m_KickPitch.Reset();
	m_KickYaw.Reset();
	m_Aiming = false;
	m_AimWeight = 0.0f;
	m_Pivot = eyePosition + Vector3(0.0f, m_Settings.pivotRaise, 0.0f);
	// 腕の長さ(肩へずらす分も含めた、ピボットからカメラまでの距離)
	m_CurrentDistance = std::sqrt(m_Settings.distance * m_Settings.distance +
		m_Settings.shoulderOffset * m_Settings.shoulderOffset);
	m_PulledIn = false;
}

void ThirdPersonCamera::Kick(float pitchRadians)
{
	m_KickPitch.Kick(pitchRadians, m_Settings.kickFrequency, m_Settings.kickDamping);
	const float side = RecoilSpring::RandomSigned(m_KickSeed) * m_Settings.kickSideShare;
	m_KickYaw.Kick(pitchRadians * side, m_Settings.kickFrequency, m_Settings.kickDamping);
}

void ThirdPersonCamera::Update(float deltaTime, const Vector2& lookDelta,
	const Vector3& eyePosition, float playerYaw, bool playerMoving, const CollisionWorld& world)
{
	// ---- 1. 向きを回す ----
	const bool looking = std::fabs(lookDelta.x) > 0.00001f || std::fabs(lookDelta.y) > 0.00001f;
	// 構えの度合い。構えている間は視点をゆっくり回して、狙いを合わせやすくする
	m_AimWeight += ((m_Aiming ? 1.0f : 0.0f) - m_AimWeight) * SmoothFactor(m_Settings.aimBlendRate, deltaTime);
	const float lookScale = 1.0f + (m_Settings.aimSensitivityScale - 1.0f) * m_AimWeight;
	m_Yaw = WrapAngle(m_Yaw + lookDelta.x * lookScale);
	m_Pitch += lookDelta.y * lookScale;
	m_Pitch = std::clamp(m_Pitch, m_Settings.pitchMinDeg * kDegToRad, m_Settings.pitchMaxDeg * kDegToRad);

	// ---- 2. 自動追従: しばらく操作しておらず、歩いている間は、プレイヤーの後ろへゆっくり回る ----
	m_IdleTime = looking ? 0.0f : m_IdleTime + deltaTime;

	// ---- クイックターン: 振り向いた先へ回り込む(自分で動かしたらやめる)----
	if (m_Swinging)
	{
		const float difference = WrapAngle(m_SwingYaw - m_Yaw);
		if (looking || std::fabs(difference) < 0.01f)
		{
			m_Swinging = false;
		}
		else
		{
			m_Yaw = WrapAngle(m_Yaw + difference * SmoothFactor(m_Settings.swingRate, deltaTime));
		}
	}
	if (m_Settings.autoFollow && playerMoving && m_IdleTime >= m_Settings.autoFollowDelay)
	{
		const float difference = WrapAngle(playerYaw - m_Yaw);
		m_Yaw = WrapAngle(m_Yaw + difference * SmoothFactor(m_Settings.autoFollowRate, deltaTime));
	}

	// ---- 3. ピボット(回転の中心)をプレイヤーへなめらかに追わせる ----
	const Vector3 desiredPivot = eyePosition + Vector3(0.0f, m_Settings.pivotRaise, 0.0f);
	m_Pivot = Vector3::Lerp(m_Pivot, desiredPivot, SmoothFactor(m_Settings.pivotFollowRate, deltaTime));

	// ---- 4. カメラを置きたい位置: ピボットから右肩へずらし、見る向きの反対へ distance 下がる ----
	// 反動の跳ね上がりは見る向きにだけ足す(m_Pitch は変えないので、戻ると元の狙いのまま)
	m_KickPitch.Update(deltaTime, m_Settings.kickFrequency, m_Settings.kickDamping);
	m_KickYaw.Update(deltaTime, m_Settings.kickFrequency, m_Settings.kickDamping);
	const Vector3 view = ViewDirection(m_Yaw + m_KickYaw.position, m_Pitch - m_KickPitch.position);
	const Vector3 right(std::cos(m_Yaw), 0.0f, -std::sin(m_Yaw)); // 画面の右
	// 構えている間は、肩へ寄った位置へなめらかに近づける
	const float distance = m_Settings.distance + (m_Settings.aimDistance - m_Settings.distance) * m_AimWeight;
	const float shoulder = m_Settings.shoulderOffset + (m_Settings.aimShoulderOffset - m_Settings.shoulderOffset) * m_AimWeight;
	Vector3 arm = right * shoulder - view * distance; // ピボット → カメラ
	const float wanted = arm.Length();
	arm /= wanted;

	// ---- 5. 壁よけ: ピボット(プレイヤーの頭)からカメラの位置へレイを飛ばし、
	//         壁に当たったらその手前まで寄せる。頭とカメラの間には必ず何も挟まらない。
	const float free = FreeDistance(world, m_Pivot, m_Pivot + arm * (wanted + m_Settings.wallMargin));
	const float allowed = std::clamp(free - m_Settings.wallMargin, kMinDistance, wanted);
	if (allowed < m_CurrentDistance)
	{
		m_CurrentDistance = allowed; // 壁にめり込まないよう、寄るときは一瞬で
	}
	else
	{
		// 離れるときはゆっくり(柱の横を通るたびにカメラがガクッと動かないように)
		m_CurrentDistance += (allowed - m_CurrentDistance) * SmoothFactor(m_Settings.distanceReturnRate, deltaTime);
	}
	m_PulledIn = m_CurrentDistance < wanted - 0.05f;

	// カメラは腕の線の上に置き、向きは view のまま(寄っても見る方向は変わらない)
	m_Eye = m_Pivot + arm * m_CurrentDistance;
	m_Target = m_Eye + view * 4.0f;
}

void ThirdPersonCamera::SwingTo(float yaw)
{
	m_SwingYaw = WrapAngle(yaw);
	m_Swinging = true;
}

void ThirdPersonCamera::Apply(Camera& camera) const
{
	camera.SetPose(m_Eye, m_Target);
}

Vector3 ThirdPersonCamera::GetMoveForward() const
{
	// 上下の角度は無視して、カメラが向いている左右の方向だけを使う
	return Vector3(std::sin(m_Yaw), 0.0f, std::cos(m_Yaw));
}
