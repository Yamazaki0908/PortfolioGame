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
	// Application runs Update at a fixed 60 Hz.
	constexpr float kDeltaTime = 1.0f / 60.0f;

	constexpr float kPi = 3.14159265359f;
	constexpr float kStickDeadZone = 0.24f;
	constexpr float kMovingSpeed = 0.1f;
	constexpr float kMaxFallSpeed = 30.0f;
	constexpr float kRespawnHeight = -20.0f;

	// Fraction of the remaining gap closed this frame, independent of frame rate.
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
	m_FlashlightOn = true;
	m_MoveState = MoveState::Idle;
}

void Player::SetMoveBasis(const Vector3& forward)
{
	Vector3 flat(forward.x, 0.0f, forward.z);
	if (flat.LengthSquared() < 0.000001f)
	{
		return;
	}
	flat.Normalize();
	m_MoveForward = flat;
}

Player::InputState Player::ReadInput() const
{
	InputState input;

	Vector2 keys(0.0f, 0.0f);
	if (Input::GetKeyPress(VK_W) || Input::GetKeyPress(VK_UP)) { keys.y += 1.0f; }
	if (Input::GetKeyPress(VK_S) || Input::GetKeyPress(VK_DOWN)) { keys.y -= 1.0f; }
	if (Input::GetKeyPress(VK_D) || Input::GetKeyPress(VK_RIGHT)) { keys.x += 1.0f; }
	if (Input::GetKeyPress(VK_A) || Input::GetKeyPress(VK_LEFT)) { keys.x -= 1.0f; }

	const DirectX::XMFLOAT2 rawStick = Input::GetLeftAnalogStick();
	Vector2 stick(rawStick.x, rawStick.y);
	const float stickLength = stick.Length();
	if (stickLength > kStickDeadZone)
	{
		// Rescale so the stick goes from 0 at the dead zone edge to 1 at full tilt.
		const float scaled = (std::min)(
			(stickLength - kStickDeadZone) / (1.0f - kStickDeadZone), 1.0f);
		stick *= scaled / stickLength;
	}
	else
	{
		stick = Vector2(0.0f, 0.0f);
	}

	input.move = keys + stick;
	if (input.move.Length() > 1.0f)
	{
		input.move.Normalize();
	}

	input.run = Input::GetKeyPress(VK_SHIFT) ||
		Input::GetButtonPress(XINPUT_LEFT_THUMB);
	input.crouchToggle = Input::GetKeyTrigger(VK_C) ||
		Input::GetButtonTrigger(XINPUT_B);
	input.flashlightToggle = Input::GetKeyTrigger(VK_F) ||
		Input::GetButtonTrigger(XINPUT_Y);
	return input;
}

void Player::Update()
{
	if (m_World == nullptr)
	{
		return;
	}

	const InputState input = m_InputEnabled ? ReadInput() : InputState{};
	if (input.crouchToggle)
	{
		m_WantsCrouch = !m_WantsCrouch;
	}
	if (input.flashlightToggle)
	{
		m_FlashlightOn = !m_FlashlightOn;
	}
	UpdateHeight(kDeltaTime);

	// Horizontal velocity eases toward the speed the input asks for.
	const Vector3 right(m_MoveForward.z, 0.0f, -m_MoveForward.x);
	const Vector3 wish = m_MoveForward * input.move.y + right * input.move.x;

	float maxSpeed = m_Settings.walkSpeed;
	if (IsCrouching())
	{
		maxSpeed = m_Settings.crouchSpeed;
	}
	else if (input.run)
	{
		maxSpeed = m_Settings.runSpeed;
	}

	const Vector3 targetVelocity = wish * maxSpeed;
	Vector3 horizontal(m_Velocity.x, 0.0f, m_Velocity.z);
	horizontal = Vector3::Lerp(horizontal, targetVelocity,
		SmoothFactor(m_Settings.acceleration, kDeltaTime));

	m_Velocity.x = horizontal.x;
	m_Velocity.z = horizontal.z;
	m_Velocity.y = (std::max)(
		m_Velocity.y - m_Settings.gravity * kDeltaTime, -kMaxFallSpeed);

	const Vector3 start = m_Transform.position;
	const CollisionWorld::MoveResult result = m_World->MoveCapsule(
		start, m_Settings.radius, m_CurrentHeight, m_Velocity * kDeltaTime);
	m_Transform.position = result.position;

	// Keep only the horizontal speed that actually happened, so walking into
	// a wall reads as standing still instead of storing speed in the wall.
	const Vector3 moved = (result.position - start) / kDeltaTime;
	m_Velocity.x = moved.x;
	m_Velocity.z = moved.z;

	m_Grounded = result.grounded;
	if (m_Grounded && m_Velocity.y < 0.0f)
	{
		m_Velocity.y = 0.0f;
	}
	if (result.hitCeiling && m_Velocity.y > 0.0f)
	{
		m_Velocity.y = 0.0f;
	}

	// Turn to face the direction of travel.
	if (GetHorizontalSpeed() > kMovingSpeed)
	{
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
		// Only stand up when there is room above. The test capsule is a little
		// thinner so walls beside the player do not count as blocking.
		const Capsule standing = CollisionWorld::MakeUprightCapsule(
			m_Transform.position, m_Settings.radius * 0.95f, targetHeight);
		if (m_World->OverlapCapsule(standing))
		{
			targetHeight = m_CurrentHeight;
			m_StandBlocked = true;
		}
	}

	m_CurrentHeight = MoveTowards(m_CurrentHeight, targetHeight,
		m_Settings.crouchTransitionSpeed * deltaTime);
}

void Player::UpdateMoveState(bool runRequested)
{
	const float speed = GetHorizontalSpeed();
	const bool moving = speed > kMovingSpeed;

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
		m_MoveState = MoveState::Run;
	}
	else
	{
		m_MoveState = MoveState::Walk;
	}
}

bool Player::IsCrouching() const
{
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
	const float yaw = m_Transform.rotation.y;
	return Vector3(std::sin(yaw), 0.0f, std::cos(yaw));
}

Vector3 Player::GetFlashlightPosition() const
{
	// 手元: 体の高さの 75% の位置で、少し前に出す
	return m_Transform.position +
		Vector3(0.0f, m_CurrentHeight * 0.75f, 0.0f) +
		GetFacing() * (m_Settings.radius + 0.05f);
}

Vector3 Player::GetFlashlightDirection() const
{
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

	// Short arrow at chest height showing which way the player faces.
	const Vector3 chest = m_Transform.position +
		Vector3(0.0f, m_CurrentHeight * 0.6f, 0.0f);
	debugDraw.AddLine(chest, chest + GetFacing() * (m_Settings.radius + 0.5f), color);
}
