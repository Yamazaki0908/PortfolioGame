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
	// これより遅ければ、その場で向きを変えられる(旋回のアニメーションを使う)
	constexpr float kTurnInPlaceSpeed = 0.3f;
	constexpr float kDegToRad = kPi / 180.0f;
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
	m_LightOut = true;
	m_LightPosition = 1.0f;
	m_DarkState = -1; // 始めた所の明るさで、出すかしまうかをすぐに決め直す
	m_DarkTimer = 0.0f;
	m_Equipment = Equipment::Unarmed;
	m_SwapPosition = 0.0f;
	m_MoveState = MoveState::Idle;
	m_Turn.kind = TurnKind::None;
	m_TurnInputTime = 0.0f;
	m_Aiming = false;
	m_AimStepping = false;
	m_AimStepTurnSpeed = 0.0f;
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
	input.runTrigger = Input::GetKeyTrigger(VK_SHIFT) ||
		Input::GetButtonTrigger(XINPUT_LEFT_THUMB);
	// 右クリック(キーボードの状態にマウスのボタンも入っている)か、LT を半分以上
	input.aim = Input::GetKeyPress(VK_RBUTTON) || Input::GetLeftTrigger() > 0.5f;
	input.crouchToggle = Input::GetKeyTrigger(VK_C) ||
		Input::GetButtonTrigger(XINPUT_B);
	input.flashlightToggle = Input::GetKeyTrigger(VK_F) ||
		Input::GetButtonTrigger(XINPUT_Y);
	input.equipmentToggle = Input::GetKeyTrigger(VK_Q) ||
		Input::GetButtonTrigger(XINPUT_UP);
	return input;
}

// =============================================================================
// ペンライトを出す・しまう
//   手で: F / Y を押すたびに、出す ⇔ しまう
//   自動: 部屋の明るさで「暗い所・明るい所」を決め、それが変わったときだけ出す・しまう。
//         2 つの値(lightDarkBelow < lightBrightAbove)の間は前の判定のまま、
//         違う明るさが続いてから変える(暗くなったら lightDrawDelay 秒ですぐ出し、明るい所では
//         lightStowDelay 秒落ち着いてからしまう。境目・明かりのちらつき・廊下の明かりの下を通るたびに繰り返さない)。
//         変わったときだけ動くので、手で切り替えた方は、次に明るさが変わるまでそのまま
//   進み: 出す・しまう先へ lightSwapSeconds かけて動かす。構えている間・リロードの途中は止めておく
// =============================================================================
void Player::UpdateLight(bool toggle)
{
	if (toggle)
	{
		m_LightOut = !m_LightOut;
	}
	if (m_Settings.autoLight && m_RoomBrightness >= 0.0f)
	{
		// 今の見えやすさ: 1 = 見えづらい(ライトがいる)、0 = 明るくてライトがいらない、-1 = その間(どちらとも言えない)
		int wanted = -1;
		if (m_RoomBrightness < m_Settings.lightDarkBelow)
		{
			wanted = 1;
		}
		else if (m_RoomBrightness > m_Settings.lightBrightAbove)
		{
			wanted = 0;
		}
		if (m_DarkState < 0)
		{
			// 始めたとき(やり直したとき)は、判定だけ決めて、ライトは今のまま
			// (タイトルの後、暗闇でライトを点けて始まる演出をそのまま生かす)。次に変わったら出す・しまう。
			// 間の明るさなら、見えづらい方
			m_DarkState = wanted < 0 ? 1 : wanted;
			m_DarkTimer = 0.0f;
		}
		else if (wanted < 0)
		{
			// 間の明るさ(炎の揺らぎで少し暗くなった、など)は、待っている時間を進めも戻しもしない
		}
		else if (wanted != m_DarkState)
		{
			m_DarkTimer += kDeltaTime;
			const float delay = wanted == 1 ? m_Settings.lightDrawDelay : m_Settings.lightStowDelay;
			if (m_DarkTimer >= delay)
			{
				m_DarkState = wanted;
				m_LightOut = wanted == 1;
				m_DarkTimer = 0.0f;
			}
		}
		else
		{
			m_DarkTimer = 0.0f;
		}
	}
	if (m_LightSwapAllowed && !m_Aiming)
	{
		const float target = m_LightOut ? 1.0f : 0.0f;
		const float step = kDeltaTime / (std::max)(m_Settings.lightSwapSeconds, 0.05f);
		m_LightPosition = target > m_LightPosition
			? (std::min)(target, m_LightPosition + step)
			: (std::max)(target, m_LightPosition - step);
	}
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
	UpdateLight(input.flashlightToggle);
	// 銃を出す ⇔ しまう。
	// 出し入れの進みを、その先へ swapSeconds かけて動かす(途中で押せば、そこから引き返す)
	if (input.equipmentToggle && m_SwapAllowed)
	{
		m_Equipment = m_Equipment == Equipment::Unarmed ? Equipment::Gun : Equipment::Unarmed;
	}
	{
		const float target = m_Equipment == Equipment::Gun ? 1.0f : 0.0f;
		const float step = kDeltaTime / (std::max)(m_Settings.swapSeconds, 0.05f);
		m_SwapPosition = target > m_SwapPosition
			? (std::min)(target, m_SwapPosition + step)
			: (std::max)(target, m_SwapPosition - step);
	}
	UpdateHeight(kDeltaTime);

	// 入力を「カメラから見た前後左右」に直す。right は前方向を 90 度回したもの。
	const Vector3 right(m_MoveForward.z, 0.0f, -m_MoveForward.x);
	const Vector3 wish = m_MoveForward * input.move.y + right * input.move.x;
	const float wishLength = wish.Length(); // 0〜1(スティックを倒した量)
	const float wishYaw = std::atan2(wish.x, wish.z);
	float& yaw = m_Transform.rotation.y;

	// ---- 銃を構える(旋回の途中なら、終わってから構える)----
	m_Aiming = input.aim && m_AimAllowed && m_Equipment == Equipment::Gun && !IsSwapping() && !IsLightSwapping() &&
		m_Grounded && !IsCrouching() && !IsTurning();

	// しゃがみ > 構え > 走る > 歩く の順で、今の最高速度を決める。
	// 構えている間は、走るボタンを押していても走らない(走りの状態・足音・曲がる速さも歩きのまま)
	float maxSpeed = m_Settings.walkSpeed;
	const bool running = input.run && !IsCrouching() && !m_Aiming;
	if (IsCrouching())
	{
		maxSpeed = m_Settings.crouchSpeed;
	}
	else if (running)
	{
		maxSpeed = m_Settings.runSpeed;
	}
	if (m_Aiming)
	{
		// 構えたままは走れない。入力の向き(体はカメラの方を向いている)で前・横・後ろの速さを変える
		const float inputLength = input.move.Length();
		maxSpeed = inputLength > 0.01f
			? AimWalkSpeedToward(input.move / inputLength)
			: m_Settings.aimWalkSpeed;
	}

	// ---- 旋回(その場で向き直る・クイックターン)を始める ----
	// 止まっていて大きく向きを変える入力が来たら、少しだけ待つ(waitingToTurn)。
	// その間に走るボタンが押されればクイックターン、押されなければその場の旋回
	bool waitingToTurn = false;
	// カメラに合わせて体を向け直している途中でも、移動の入力が来たらすぐやめて歩き出す
	// (旋回が終わるまで動けないと、カメラを回した直後に歩こうとしたときに引っかかる)
	if (IsTurning() && m_Turn.kind != TurnKind::Quick && !m_Turn.fromInput && m_HasMoveInput)
	{
		m_Turn.kind = TurnKind::None;
	}
	if (!m_Aiming && !IsTurning() && m_HasMoveInput && m_Grounded && !IsCrouching())
	{
		const float difference = WrapAngle(wishYaw - yaw);
		const bool wantsTurnInPlace = m_Settings.turnInPlace && m_Settings.turnInPlaceOnMove &&
			GetHorizontalSpeed() < kTurnInPlaceSpeed &&
			std::fabs(difference) >= m_Settings.turnInPlaceMinDeg * kDegToRad;
		m_TurnInputTime = wantsTurnInPlace ? m_TurnInputTime + kDeltaTime : 0.0f;
		if (m_Settings.quickTurn && input.runTrigger &&
			std::fabs(difference) >= m_Settings.quickTurnMinDeg * kDegToRad &&
			StartTurn(TurnKind::Quick, std::copysign(kPi, m_QuickTurnCurve.Total()), true))
		{
			// 振り向く向きはアニメーションの向きに合わせる(どちら回りでも 180 度)
		}
		else if (wantsTurnInPlace)
		{
			// 旋回のアニメーションがないときは、待たずに普通に向きを変える
			const TurnKind kind = difference > 0.0f ? TurnKind::Right : TurnKind::Left;
			if (CurveFor(kind).IsValid())
			{
				// 待っている間は、向きも速さも変えない
				waitingToTurn = m_TurnInputTime < m_Settings.turnInputBuffer;
				if (!waitingToTurn)
				{
					StartTurn(kind, difference, true);
				}
			}
		}
	}
	else
	{
		m_TurnInputTime = 0.0f;
	}
	if (IsTurning())
	{
		UpdateTurn(kDeltaTime);
	}

	// ---- 向き: 入力の方向へ向く。1 秒に回れる角度には上限がある ----
	// 入力があればその方向へ、なければ(moveAlongFacing でないとき)止まるまで進んでいる方向へ
	const bool steering = m_HasMoveInput ||
		(!m_Settings.moveAlongFacing && GetHorizontalSpeed() > kMovingSpeed);
	m_AimStepTurnSpeed = 0.0f;
	if (!m_Aiming)
	{
		m_AimStepping = false;
	}
	if (m_Aiming)
	{
		// 構えている間は、カメラの向いている方へ体を向ける(狙う方向 = カメラの向き)
		const float cameraYaw = std::atan2(m_MoveForward.x, m_MoveForward.z);
		const float difference = WrapAngle(cameraYaw - yaw);
		const bool moving = m_HasMoveInput || GetHorizontalSpeed() > kMovingSpeed;
		if (moving || !m_Settings.aimPlantFeet)
		{
			// 歩いている間は、いつもカメラの方へ(横歩き・後ろ歩きの向きがずれないように)
			m_AimStepping = false;
			yaw = WrapAngle(yaw + difference * SmoothFactor(m_Settings.aimTurnRate, kDeltaTime));
		}
		else
		{
			// 立ち止まっている間は足を床に着けたまま、上半身のひねりで狙う。
			// 狙う向きが体の正面から aimHoldDeg をはみ出したら、足を踏み替えて向き直る
			if (!m_AimStepping && std::fabs(difference) > m_Settings.aimHoldDeg * kDegToRad)
			{
				m_AimStepping = true;
			}
			if (m_AimStepping)
			{
				const float maxStep = m_Settings.aimStepMaxTurnSpeedDeg * kDegToRad * kDeltaTime;
				const float step = std::clamp(difference * SmoothFactor(m_Settings.aimStepTurnRate, kDeltaTime), -maxStep, maxStep);
				yaw = WrapAngle(yaw + step);
				m_AimStepTurnSpeed = step / kDeltaTime;
				if (std::fabs(difference - step) < m_Settings.aimStepDoneDeg * kDegToRad)
				{
					m_AimStepping = false;
				}
			}
		}
	}
	else if (!IsTurning() && !waitingToTurn && steering)
	{
		// 入力があれば入力の方向(押した瞬間から体が回り始める)、なければ進んでいる方向へ向く
		const float targetYaw = m_HasMoveInput
			? wishYaw
			: std::atan2(m_Velocity.x, m_Velocity.z);
		const float difference = WrapAngle(targetYaw - yaw);
		const float maxStep = (running ? m_Settings.maxTurnSpeedRunDeg : m_Settings.maxTurnSpeedWalkDeg) *
			kDegToRad * kDeltaTime;
		const float step = std::clamp(difference * SmoothFactor(m_Settings.turnSpeed, kDeltaTime), -maxStep, maxStep);
		yaw = WrapAngle(yaw + step);
	}

	// ---- 速度を決める ----
	Vector3 horizontal(m_Velocity.x, 0.0f, m_Velocity.z);
	if (m_Settings.moveAlongFacing && !m_Aiming)
	{
		// 体の正面へ進む。入力が体の正面からずれているほど遅く(真横より後ろなら 0)。
		// 旋回中は足を止める
		const Vector3 facing = GetFacing();
		float target = 0.0f;
		if (m_HasMoveInput && !IsTurning() && !waitingToTurn)
		{
			const float alignment = (std::max)(std::cos(WrapAngle(wishYaw - yaw)), 0.0f);
			target = maxSpeed * wishLength * alignment;
		}
		// 今の速さは、前のフレームで実際に動けた速度の正面の成分(壁に当たって止まれば 0)
		float speed = (std::max)(horizontal.Dot(facing), 0.0f);
		const float rate = target > speed ? m_Settings.acceleration : m_Settings.deceleration;
		speed += (target - speed) * SmoothFactor(rate, kDeltaTime);
		horizontal = facing * speed;
	}
	else
	{
		// 入力の方向へそのまま進む(構えているときは後ろ歩き・横歩き)。目標の速度へなめらかに近づける
		// 走っている途中で構えたら、強くブレーキをかけて、すぐ構えて歩く速さまで落とす
		const Vector3 targetVelocity = (IsTurning() ? Vector3::Zero : wish) * maxSpeed;
		const float rate = targetVelocity.LengthSquared() > horizontal.LengthSquared()
			? m_Settings.acceleration
			: (m_Aiming ? m_Settings.aimBrake : m_Settings.deceleration);
		horizontal = Vector3::Lerp(horizontal, targetVelocity, SmoothFactor(rate, kDeltaTime));
	}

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

	if (m_Transform.position.y < kRespawnHeight)
	{
		Respawn();
		return;
	}

	UpdateMoveState(running);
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

// =============================================================================
// 旋回(その場で向き直る・クイックターン)
// =============================================================================

float Player::TurnCurve::Sample(float time) const
{
	if (!IsValid())
	{
		return 0.0f;
	}
	// 等間隔に並んだ点の間を直線でつなぐ
	const float position = std::clamp(time / duration, 0.0f, 1.0f) * static_cast<float>(yaw.size() - 1);
	const std::size_t a = (std::min)(static_cast<std::size_t>(position), yaw.size() - 2);
	const float t = position - static_cast<float>(a);
	return yaw[a] + (yaw[a + 1] - yaw[a]) * t;
}

void Player::SetTurnCurves(const TurnCurve& left, const TurnCurve& right, const TurnCurve& quick)
{
	m_TurnLeftCurve = left;
	m_TurnRightCurve = right;
	m_QuickTurnCurve = quick;
}

const Player::TurnCurve& Player::CurveFor(TurnKind kind) const
{
	switch (kind)
	{
	case TurnKind::Left: return m_TurnLeftCurve;
	case TurnKind::Right: return m_TurnRightCurve;
	default: return m_QuickTurnCurve;
	}
}

bool Player::RequestTurnInPlace(float angle)
{
	if (IsTurning() || !m_Settings.turnInPlace || !m_Grounded || IsCrouching() ||
		GetHorizontalSpeed() >= kTurnInPlaceSpeed)
	{
		return false;
	}
	return StartTurn(angle > 0.0f ? TurnKind::Right : TurnKind::Left, angle, false);
}

bool Player::StartTurn(TurnKind kind, float angle, bool fromInput)
{
	const TurnCurve& curve = CurveFor(kind);
	// アニメーションがない、または逆回りのアニメーションしかないときは旋回しない(なめらかに向く)
	if (!curve.IsValid() || curve.Total() * angle <= 0.0f)
	{
		return false;
	}
	m_Turn.kind = kind;
	m_Turn.time = 0.0f;
	m_Turn.rate = kind == TurnKind::Quick ? m_Settings.quickTurnRate : m_Settings.turnInPlaceRate;
	m_Turn.serial += 1;
	m_Turn.startYaw = m_Transform.rotation.y;
	m_Turn.angle = angle;
	m_Turn.fromInput = fromInput;
	return true;
}

void Player::UpdateTurn(float deltaTime)
{
	const TurnCurve& curve = CurveFor(m_Turn.kind);
	m_Turn.time += deltaTime * m_Turn.rate;

	// アニメーションで回った角度だけ回す。回りたい角度に届いたらそこで止める
	// (旋回のアニメーションは約 175 度回るので、90 度なら途中まで使う)
	const float wanted = std::fabs(m_Turn.angle);
	const float turned = (std::min)(std::fabs(curve.Sample(m_Turn.time)), wanted);
	m_Transform.rotation.y = WrapAngle(m_Turn.startYaw + std::copysign(turned, m_Turn.angle));

	const bool reached = turned >= wanted - 0.001f;
	const bool clipEnded = m_Turn.time >= curve.duration;
	// その場の旋回は、残りが少なく移動の入力があれば、歩き出しへつなぐ(残りは普通に向きを変える)
	const bool exitToWalk = m_Turn.kind != TurnKind::Quick && m_HasMoveInput &&
		wanted - turned < m_Settings.turnExitDeg * kDegToRad;
	if (reached || clipEnded)
	{
		// アニメーションが回りたい角度より少し手前で終わったときは、残りをそろえる
		m_Transform.rotation.y = WrapAngle(m_Turn.startYaw + m_Turn.angle);
		m_Turn.kind = TurnKind::None;
	}
	else if (exitToWalk)
	{
		m_Turn.kind = TurnKind::None;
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

float Player::AimWalkSpeedToward(const Vector2& direction) const
{
	// 前後の速さと横の速さを楕円でつなぐ(斜めはその間の速さ)
	const float forward = (std::max)(direction.y >= 0.0f ? m_Settings.aimWalkSpeed : m_Settings.aimWalkSpeedBack, 0.05f);
	const float side = (std::max)(m_Settings.aimWalkSpeedSide, 0.05f);
	const float a = direction.y / forward;
	const float b = direction.x / side;
	const float length = std::sqrt(a * a + b * b);
	return length > 0.0001f ? 1.0f / length : forward;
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
