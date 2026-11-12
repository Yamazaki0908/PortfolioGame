#pragma once

#include <SimpleMath.h>

#include "Collision.h"
#include "GameObject.h"

class DebugDraw;

// Player character: walks, runs, and crouches as an upright capsule that
// slides along the CollisionWorld. Transform.position is the feet position.
class Player : public GameObject
{
public:
	struct Settings
	{
		float walkSpeed = 3.0f;      // units per second
		float runSpeed = 6.0f;
		float crouchSpeed = 1.5f;
		float acceleration = 14.0f;  // higher reaches the target speed sooner
		float turnSpeed = 12.0f;
		float gravity = 20.0f;
		float radius = 0.35f;
		float standHeight = 1.8f;
		float crouchHeight = 1.0f;
		float crouchTransitionSpeed = 6.0f; // height change per second
	};

	// Exposed so later systems (noise, perception) can react to how the
	// player moves.
	enum class MoveState
	{
		Idle,
		Walk,
		Run,
		Crouch,
		CrouchWalk,
		Fall,
	};

	Player(const CollisionWorld* world,
		const DirectX::SimpleMath::Vector3& spawnPosition);

	void Init() override;
	void Update() override;

	// Movement input is relative to this direction (usually the camera).
	void SetMoveBasis(const DirectX::SimpleMath::Vector3& forward);
	void SetInputEnabled(bool enabled) { m_InputEnabled = enabled; }
	void Respawn();

	Settings& GetSettings() { return m_Settings; }
	const Settings& GetSettings() const { return m_Settings; }

	Capsule GetCapsule() const;
	float GetCurrentHeight() const { return m_CurrentHeight; }
	DirectX::SimpleMath::Vector3 GetEyePosition() const;
	DirectX::SimpleMath::Vector3 GetFacing() const;
	DirectX::SimpleMath::Vector3 GetVelocity() const { return m_Velocity; }
	float GetHorizontalSpeed() const;

	MoveState GetMoveState() const { return m_MoveState; }
	static const char* GetMoveStateName(MoveState state);
	bool IsGrounded() const { return m_Grounded; }
	bool IsCrouching() const;
	bool IsStandBlocked() const { return m_StandBlocked; }

	// ---- 懐中電灯(F キー / Y ボタンで点灯・消灯) ----
	// 点けると周りが見えるが、敵からも見つかりやすくなる。
	bool IsFlashlightOn() const { return m_FlashlightOn; }
	void SetFlashlightOn(bool on) { m_FlashlightOn = on; }
	// 手元の位置(しゃがむと一緒に下がる)と、向いている方向から少し下を照らす向き
	DirectX::SimpleMath::Vector3 GetFlashlightPosition() const;
	DirectX::SimpleMath::Vector3 GetFlashlightDirection() const;

	void AddDebugShapes(DebugDraw& debugDraw) const;

private:
	struct InputState
	{
		DirectX::SimpleMath::Vector2 move{ 0.0f, 0.0f };
		bool run = false;
		bool crouchToggle = false;
		bool flashlightToggle = false;
	};

	InputState ReadInput() const;
	void UpdateHeight(float deltaTime);
	void UpdateMoveState(bool runRequested);

	const CollisionWorld* m_World = nullptr;
	Settings m_Settings;
	DirectX::SimpleMath::Vector3 m_SpawnPosition;
	DirectX::SimpleMath::Vector3 m_MoveForward{ 0.0f, 0.0f, 1.0f };
	DirectX::SimpleMath::Vector3 m_Velocity{ 0.0f, 0.0f, 0.0f };
	float m_CurrentHeight = 1.8f;
	bool m_WantsCrouch = false;
	bool m_StandBlocked = false;
	bool m_Grounded = false;
	bool m_InputEnabled = true;
	bool m_FlashlightOn = true; // 最初は点けた状態で始まる
	MoveState m_MoveState = MoveState::Idle;
};
