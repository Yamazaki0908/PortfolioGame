#pragma once

#include <SimpleMath.h>

#include "Collision.h"
#include "GameObject.h"

class DebugDraw;

// =============================================================================
// プレイヤー
//
// 立ったカプセルとして、歩く・走る・しゃがむ。壁に当たると CollisionWorld で
// 沿って滑る。Transform.position は「足元」の位置(カプセルの一番下)。
//
// 毎フレームの流れ(Update):
//   入力を読む → しゃがみ・懐中電灯の切り替え → 高さを変える →
//   速度を決める → 当たり判定つきで動く → 向きを変える → 動きの状態を決める
// =============================================================================
class Player : public GameObject
{
public:
	// 調整用の数値。ImGui のプレイヤーウィンドウから変えられる。
	struct Settings
	{
		float walkSpeed = 3.0f;      // 歩く速さ(1 秒に進む距離)
		// 走る速さ。走りのアニメーション(1 秒に約 3.1m 進む)を速めに再生して自然に見える範囲にしている
		float runSpeed = 4.5f;
		float crouchSpeed = 1.5f;    // しゃがみ歩きの速さ
		float acceleration = 14.0f;  // 大きいほど早く目標の速さになる(止まるときも同じ)
		float turnSpeed = 12.0f;     // 大きいほど早く進む方向を向く
		float gravity = 20.0f;       // 重力の強さ
		float radius = 0.35f;        // カプセルの半径
		float standHeight = 1.8f;    // 立っているときの身長
		float crouchHeight = 1.0f;   // しゃがんだときの身長
		float crouchTransitionSpeed = 6.0f; // しゃがむ・立つときに 1 秒で変わる高さ
	};

	// 今どう動いているか。敵の知覚(見つかりやすさ)や、
	// 11/26 からの音の仕組み(足音の大きさ)が、これを見て反応する。
	enum class MoveState
	{
		Idle,       // 立ち止まっている
		Walk,       // 歩いている
		Run,        // 走っている
		Crouch,     // しゃがんで止まっている
		CrouchWalk, // しゃがんで歩いている
		Fall,       // 空中にいる
	};

	Player(const CollisionWorld* world,
		const DirectX::SimpleMath::Vector3& spawnPosition);

	void Init() override;
	void Update() override;

	// 移動の基準になる前方向(普通はカメラの向き)。
	// W キーで「カメラから見て奥」へ進むようにするため、Game が毎フレーム渡す。
	void SetMoveBasis(const DirectX::SimpleMath::Vector3& forward);
	// false にすると入力を読まない(ImGui に文字を打っている間など)
	void SetInputEnabled(bool enabled) { m_InputEnabled = enabled; }
	// 移動の入力(キーかスティック)が入っているか。
	// カメラが切り替わったときの「入力の引き継ぎ」で、手を離したかを見るのに使う。
	bool HasMoveInput() const { return m_HasMoveInput; }
	// 最初の位置・状態に戻す
	void Respawn();

	Settings& GetSettings() { return m_Settings; }
	const Settings& GetSettings() const { return m_Settings; }

	// 今の体の形(しゃがむと低くなる)
	Capsule GetCapsule() const;
	float GetCurrentHeight() const { return m_CurrentHeight; }
	// 目の位置(頭のてっぺんより少し下)
	DirectX::SimpleMath::Vector3 GetEyePosition() const;
	// 向いている方向(水平、長さ 1)
	DirectX::SimpleMath::Vector3 GetFacing() const;
	DirectX::SimpleMath::Vector3 GetVelocity() const { return m_Velocity; }
	// 水平方向の速さ(落ちる速さは含めない)
	float GetHorizontalSpeed() const;

	MoveState GetMoveState() const { return m_MoveState; }
	static const char* GetMoveStateName(MoveState state);
	bool IsGrounded() const { return m_Grounded; }
	// しゃがんでいる、または立ち上がる途中
	bool IsCrouching() const;
	// 立ち上がりたいのに、頭の上が塞がっていて立てない
	bool IsStandBlocked() const { return m_StandBlocked; }

	// ---- 持っているもの(Q キー / 十字キーの上で持ち替え) ----
	// ライトを持っているときは右手でライトを構え、銃を持っているときは銃を下げて持つ。
	// 銃を持っている間、ライトは腰に付けて消している(暗い中を進むことになる)。
	enum class Equipment
	{
		Flashlight,
		Gun,
	};
	Equipment GetEquipment() const { return m_Equipment; }
	void SetEquipment(Equipment equipment) { m_Equipment = equipment; }

	// ---- 懐中電灯(F キー / Y ボタンで点灯・消灯) ----
	// 点けると周りが見えるが、敵からも見つかりやすくなる。銃を持っている間は消えている。
	bool IsFlashlightOn() const { return m_Equipment == Equipment::Flashlight && m_FlashlightOn; }
	void SetFlashlightOn(bool on) { m_FlashlightOn = on; }
	// ライトの位置と向き。3D モデルの手に持ったライトがあれば、そのレンズの位置と光の向き
	// (SetHeldLight で毎フレーム受け取る)。なければ、体の手元から正面の少し下を照らす向き。
	// 敵の判定(光が見えるか)もこれを使うので、画面の光と判定がずれない。
	DirectX::SimpleMath::Vector3 GetFlashlightPosition() const;
	DirectX::SimpleMath::Vector3 GetFlashlightDirection() const;
	void SetHeldLight(const DirectX::SimpleMath::Vector3& lensPosition, const DirectX::SimpleMath::Vector3& beamDirection)
	{
		m_HeldLightPosition = lensPosition;
		m_HeldLightDirection = beamDirection;
		m_HasHeldLight = true;
	}
	void ClearHeldLight() { m_HasHeldLight = false; }

	// 体のカプセル(動きの状態で色が変わる)と、向いている方向の線を描く
	void AddDebugShapes(DebugDraw& debugDraw) const;

private:
	// 1 フレーム分の入力をまとめたもの
	struct InputState
	{
		DirectX::SimpleMath::Vector2 move{ 0.0f, 0.0f }; // x = 左右、y = 前後(長さ 1 以下)
		bool run = false;              // 走るボタンを押している
		bool crouchToggle = false;     // しゃがむボタンを押した瞬間
		bool flashlightToggle = false; // 懐中電灯のボタンを押した瞬間
		bool equipmentToggle = false;  // 持ち替えのボタンを押した瞬間
	};

	InputState ReadInput() const;
	// しゃがむ・立つときに、身長を少しずつ変える
	void UpdateHeight(float deltaTime);
	// 速さや接地から、今の動きの状態(MoveState)を決める
	void UpdateMoveState(bool runRequested);

	const CollisionWorld* m_World = nullptr;
	Settings m_Settings;
	DirectX::SimpleMath::Vector3 m_SpawnPosition;
	DirectX::SimpleMath::Vector3 m_MoveForward{ 0.0f, 0.0f, 1.0f }; // 移動の基準の前方向
	DirectX::SimpleMath::Vector3 m_Velocity{ 0.0f, 0.0f, 0.0f };
	float m_CurrentHeight = 1.8f;  // 今の身長(しゃがむ途中は立ちとしゃがみの間)
	bool m_WantsCrouch = false;    // しゃがみたいか(ボタンで切り替え)
	bool m_StandBlocked = false;
	bool m_Grounded = false;
	bool m_InputEnabled = true;
	bool m_HasMoveInput = false;
	bool m_FlashlightOn = true; // 最初は点けた状態で始まる
	DirectX::SimpleMath::Vector3 m_HeldLightPosition{ 0.0f, 0.0f, 0.0f }; // 手に持ったライトのレンズ
	DirectX::SimpleMath::Vector3 m_HeldLightDirection{ 0.0f, 0.0f, 1.0f }; // 手に持ったライトの光の向き
	bool m_HasHeldLight = false;
	Equipment m_Equipment = Equipment::Flashlight; // 最初はライトを持っている
	MoveState m_MoveState = MoveState::Idle;
};
