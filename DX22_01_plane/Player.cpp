#include "Player.h"

#include <algorithm>
#include <cmath>

#include "DebugDraw.h"
#include "input.h"

using DirectX::SimpleMath::Color;
using DirectX::SimpleMath::Vector2;
using DirectX::SimpleMath::Vector3;

namespace
{
	// Application は Update を 60Hz 固定で呼ぶので、1 フレームは 1/60 秒
	constexpr float kDeltaTime = 1.0f / 60.0f;

	constexpr float kPi = 3.14159265359f;
	// スティックをこれより小さく倒したときは無視する(スティックの小さなズレで勝手に動かないように)
	constexpr float kStickDeadZone = 0.24f;
	// これより遅ければ「止まっている」とみなす
	constexpr float kMovingSpeed = 0.1f;
	// 落ちる速さの上限
	constexpr float kMaxFallSpeed = 30.0f;
	// ここより下に落ちたら、最初の位置に戻す(床の外に落ちたときの保険)
	constexpr float kRespawnHeight = -20.0f;

	// 目標との差のうち、このフレームで縮める割合を返す。
	// exp を使うと、フレームレートが変わっても同じなめらかさで近づく。
	float SmoothFactor(float rate, float deltaTime)
	{
		return 1.0f - std::exp(-rate * deltaTime);
	}

	// 角度を -π〜π にそろえる(359 度と -1 度を同じ向きとして扱うため)
	float WrapAngle(float angle)
	{
		while (angle > kPi) { angle -= 2.0f * kPi; }
		while (angle < -kPi) { angle += 2.0f * kPi; }
		return angle;
	}

	// current を target へ、最大 maxDelta だけ近づける(行き過ぎない)
	float MoveTowards(float current, float target, float maxDelta)
	{
		if (std::fabs(target - current) <= maxDelta)
		{
			return target;
		}
		return current + (target > current ? maxDelta : -maxDelta);
	}
}

Player::Player(const CollisionWorld* world, const Vector3& spawnPosition)
	: m_World(world), m_SpawnPosition(spawnPosition)
{
}

void Player::Init()
{
	Respawn();
}

void Player::Respawn()
{
	m_Transform.position = m_SpawnPosition;
	m_Transform.rotation = Vector3(0.0f, 0.0f, 0.0f);
	m_Velocity = Vector3(0.0f, 0.0f, 0.0f);
	m_CurrentHeight = m_Settings.standHeight;
	m_WantsCrouch = false;
	m_StandBlocked = false;
	m_Grounded = false;
	m_HasMoveInput = false;
	m_FlashlightOn = true;
	m_Equipment = Equipment::Flashlight;
	m_MoveState = MoveState::Idle;
}

void Player::SetMoveBasis(const Vector3& forward)
{
	// カメラが下を向いていても前に進めるように、上下の成分を消して水平にする
	Vector3 flat(forward.x, 0.0f, forward.z);
	if (flat.LengthSquared() < 0.000001f)
	{
		return; // 真上・真下を向いているときは前の向きのまま
	}
	flat.Normalize();
	m_MoveForward = flat;
}

Player::InputState Player::ReadInput() const
{
	InputState input;

	// キーボード: 押されているキーを前後左右の数値にする
	Vector2 keys(0.0f, 0.0f);
	if (Input::GetKeyPress(VK_W) || Input::GetKeyPress(VK_UP)) { keys.y += 1.0f; }
	if (Input::GetKeyPress(VK_S) || Input::GetKeyPress(VK_DOWN)) { keys.y -= 1.0f; }
	if (Input::GetKeyPress(VK_D) || Input::GetKeyPress(VK_RIGHT)) { keys.x += 1.0f; }
	if (Input::GetKeyPress(VK_A) || Input::GetKeyPress(VK_LEFT)) { keys.x -= 1.0f; }

	// ゲームパッドの左スティック
	const DirectX::XMFLOAT2 rawStick = Input::GetLeftAnalogStick();
	Vector2 stick(rawStick.x, rawStick.y);
	const float stickLength = stick.Length();
	if (stickLength > kStickDeadZone)
	{
		// 無視する範囲の端で 0、いっぱいに倒して 1 になるように数値を付け直す。
		// こうしないと、少し倒しただけで急に 0.24 の速さで動き出してしまう。
		const float scaled = (std::min)(
			(stickLength - kStickDeadZone) / (1.0f - kStickDeadZone), 1.0f);
		stick *= scaled / stickLength;
	}
	else
	{
		stick = Vector2(0.0f, 0.0f);
	}

	// 斜め入力で速くならないように、長さを 1 までに抑える
	input.move = keys + stick;
	if (input.move.Length() > 1.0f)
	{
		input.move.Normalize();
	}

	// Press は押している間ずっと、Trigger は押した瞬間だけ true
	input.run = Input::GetKeyPress(VK_SHIFT) ||
		Input::GetButtonPress(XINPUT_LEFT_THUMB);
	input.crouchToggle = Input::GetKeyTrigger(VK_C) ||
		Input::GetButtonTrigger(XINPUT_B);
	input.flashlightToggle = Input::GetKeyTrigger(VK_F) ||
		Input::GetButtonTrigger(XINPUT_Y);
	input.equipmentToggle = Input::GetKeyTrigger(VK_Q) ||
		Input::GetButtonTrigger(XINPUT_UP);
	return input;
}

void Player::Update()
{
	if (m_World == nullptr)
	{
		return;
	}

	// ---- 入力と切り替え ----
	const InputState input = m_InputEnabled ? ReadInput() : InputState{};
	m_HasMoveInput = input.move.LengthSquared() > 0.01f;
	if (input.crouchToggle)
	{
		m_WantsCrouch = !m_WantsCrouch;
	}
	// 懐中電灯の点灯・消灯は、ライトを持っているときだけ
	if (input.flashlightToggle && m_Equipment == Equipment::Flashlight)
	{
		m_FlashlightOn = !m_FlashlightOn;
	}
	// ライト ⇔ 銃 の持ち替え(ライトを点けていたかどうかは覚えておき、戻したら元どおり)
	if (input.equipmentToggle)
	{
		m_Equipment = m_Equipment == Equipment::Flashlight ? Equipment::Gun : Equipment::Flashlight;
	}
	UpdateHeight(kDeltaTime);

	// ---- 速度を決める ----
	// 入力を「カメラから見た前後左右」に直す。right は前方向を 90 度回したもの。
	const Vector3 right(m_MoveForward.z, 0.0f, -m_MoveForward.x);
	const Vector3 wish = m_MoveForward * input.move.y + right * input.move.x;

	// しゃがみ > 走る > 歩く の順で、今の最高速度を決める
	float maxSpeed = m_Settings.walkSpeed;
	if (IsCrouching())
	{
		maxSpeed = m_Settings.crouchSpeed;
	}
	else if (input.run)
	{
		maxSpeed = m_Settings.runSpeed;
	}

	// 水平の速度は、目標の速度へなめらかに近づける(急に止まったり急に最高速にならない)
	const Vector3 targetVelocity = wish * maxSpeed;
	Vector3 horizontal(m_Velocity.x, 0.0f, m_Velocity.z);
	horizontal = Vector3::Lerp(horizontal, targetVelocity,
		SmoothFactor(m_Settings.acceleration, kDeltaTime));

	m_Velocity.x = horizontal.x;
	m_Velocity.z = horizontal.z;
	// 縦の速度は重力で毎フレーム下向きに増える(上限あり)
	m_Velocity.y = (std::max)(
		m_Velocity.y - m_Settings.gravity * kDeltaTime, -kMaxFallSpeed);

	// ---- 当たり判定つきで動く ----
	const Vector3 start = m_Transform.position;
	const CollisionWorld::MoveResult result = m_World->MoveCapsule(
		start, m_Settings.radius, m_CurrentHeight, m_Velocity * kDeltaTime);
	m_Transform.position = result.position;

	// 実際に動けた分だけを速度として残す。こうしないと、壁に向かって歩き続けたときに
	// 「速度はあるのに動いていない」状態になり、状態が Walk のままになってしまう。
	const Vector3 moved = (result.position - start) / kDeltaTime;
	m_Velocity.x = moved.x;
	m_Velocity.z = moved.z;

	// 床に着いたら落ちる速度を 0 に、天井に頭をぶつけたら上がる速度を 0 にする
	m_Grounded = result.grounded;
	if (m_Grounded && m_Velocity.y < 0.0f)
	{
		m_Velocity.y = 0.0f;
	}
	if (result.hitCeiling && m_Velocity.y > 0.0f)
	{
		m_Velocity.y = 0.0f;
	}

	// ---- 向き: 進んでいる方向へなめらかに向く ----
	if (GetHorizontalSpeed() > kMovingSpeed)
	{
		// atan2(x, z) で、+z を 0 度とした向きの角度になる
		const float targetYaw = std::atan2(m_Velocity.x, m_Velocity.z);
		const float difference = WrapAngle(targetYaw - m_Transform.rotation.y);
		m_Transform.rotation.y = WrapAngle(m_Transform.rotation.y +
			difference * SmoothFactor(m_Settings.turnSpeed, kDeltaTime));
	}

	if (m_Transform.position.y < kRespawnHeight)
	{
		Respawn();
		return;
	}

	UpdateMoveState(input.run);
}

void Player::UpdateHeight(float deltaTime)
{
	float targetHeight = m_WantsCrouch
		? m_Settings.crouchHeight
		: m_Settings.standHeight;

	m_StandBlocked = false;
	if (targetHeight > m_CurrentHeight && m_World != nullptr)
	{
		// 立ち上がるのは、頭の上に空きがあるときだけ。
		// 立った姿のカプセルを置いてみて、何かと重なるなら立たない。
		// 半径を少しだけ細くしているのは、横の壁にくっついているだけで
		// 「塞がっている」と判定されないようにするため。
		const Capsule standing = CollisionWorld::MakeUprightCapsule(
			m_Transform.position, m_Settings.radius * 0.95f, targetHeight);
		if (m_World->OverlapCapsule(standing))
		{
			targetHeight = m_CurrentHeight;
			m_StandBlocked = true;
		}
	}

	// 一瞬で変えず、1 秒に crouchTransitionSpeed ずつ高さを変える
	m_CurrentHeight = MoveTowards(m_CurrentHeight, targetHeight,
		m_Settings.crouchTransitionSpeed * deltaTime);
}

void Player::UpdateMoveState(bool runRequested)
{
	const float speed = GetHorizontalSpeed();
	const bool moving = speed > kMovingSpeed;

	// 上から順に優先: 空中 > しゃがみ > 止まっている > 走り > 歩き
	if (!m_Grounded)
	{
		m_MoveState = MoveState::Fall;
	}
	else if (IsCrouching())
	{
		m_MoveState = moving ? MoveState::CrouchWalk : MoveState::Crouch;
	}
	else if (!moving)
	{
		m_MoveState = MoveState::Idle;
	}
	else if (runRequested && speed > m_Settings.walkSpeed + 0.1f)
	{
		// 走るボタンを押していても、歩きの速さを超えるまでは Walk のまま
		// (走り出しの加速中や、壁に押し付けているとき)
		m_MoveState = MoveState::Run;
	}
	else
	{
		m_MoveState = MoveState::Walk;
	}
}

bool Player::IsCrouching() const
{
	// しゃがみボタンを押している間に加えて、立ち上がる途中(まだ低い)もしゃがみ扱い
	return m_WantsCrouch ||
		m_CurrentHeight < m_Settings.standHeight - 0.01f;
}

Capsule Player::GetCapsule() const
{
	return CollisionWorld::MakeUprightCapsule(
		m_Transform.position, m_Settings.radius, m_CurrentHeight);
}

Vector3 Player::GetEyePosition() const
{
	return m_Transform.position +
		Vector3(0.0f, (std::max)(m_CurrentHeight - 0.1f, 0.0f), 0.0f);
}

Vector3 Player::GetFacing() const
{
	// 角度 0 で +z を向く(atan2(x, z) の逆)
	const float yaw = m_Transform.rotation.y;
	return Vector3(std::sin(yaw), 0.0f, std::cos(yaw));
}

Vector3 Player::GetFlashlightPosition() const
{
	if (m_HasHeldLight)
	{
		return m_HeldLightPosition; // 手に持ったライトのレンズ
	}
	// 手元: 体の高さの 75% の位置で、少し前に出す
	return m_Transform.position +
		Vector3(0.0f, m_CurrentHeight * 0.75f, 0.0f) +
		GetFacing() * (m_Settings.radius + 0.05f);
}

Vector3 Player::GetFlashlightDirection() const
{
	if (m_HasHeldLight)
	{
		return m_HeldLightDirection; // 手に持ったライトの光の向き
	}
	// 正面より少し下向き(足元から前方の床を照らす)
	Vector3 direction = GetFacing() + Vector3(0.0f, -0.25f, 0.0f);
	direction.Normalize();
	return direction;
}

float Player::GetHorizontalSpeed() const
{
	return Vector2(m_Velocity.x, m_Velocity.z).Length();
}

const char* Player::GetMoveStateName(MoveState state)
{
	switch (state)
	{
	case MoveState::Idle: return "Idle";
	case MoveState::Walk: return "Walk";
	case MoveState::Run: return "Run";
	case MoveState::Crouch: return "Crouch";
	case MoveState::CrouchWalk: return "CrouchWalk";
	case MoveState::Fall: return "Fall";
	}
	return "Unknown";
}

void Player::AddDebugShapes(DebugDraw& debugDraw) const
{
	// 動きの状態で色を変える: 白 = 止まる、緑 = 歩く、赤 = 走る、青 = しゃがみ、黄 = 空中
	Color color(0.9f, 0.9f, 0.9f, 1.0f);
	switch (m_MoveState)
	{
	case MoveState::Walk: color = Color(0.3f, 1.0f, 0.3f, 1.0f); break;
	case MoveState::Run: color = Color(1.0f, 0.35f, 0.2f, 1.0f); break;
	case MoveState::Crouch:
	case MoveState::CrouchWalk: color = Color(0.3f, 0.6f, 1.0f, 1.0f); break;
	case MoveState::Fall: color = Color(1.0f, 1.0f, 0.2f, 1.0f); break;
	default: break;
	}

	const Capsule capsule = GetCapsule();
	debugDraw.AddCapsule(capsule.start, capsule.end, capsule.radius, color);

	// 胸の高さから、向いている方向へ短い線を出す
	const Vector3 chest = m_Transform.position +
		Vector3(0.0f, m_CurrentHeight * 0.6f, 0.0f);
	debugDraw.AddLine(chest, chest + GetFacing() * (m_Settings.radius + 0.5f), color);
}
