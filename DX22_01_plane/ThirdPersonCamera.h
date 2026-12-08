#pragma once

#include <SimpleMath.h>

#include "RecoilSpring.h"

class Camera;
class CollisionWorld;

// =============================================================================
// 三人称カメラ(プレイヤーの肩越しに後ろから映す)
//
// しくみ:
//   1. 回転の中心(ピボット)= プレイヤーの目の高さ。しゃがむと一緒に下がる。
//   2. 向き(yaw = 左右、pitch = 上下)はマウスか右スティックで回す。
//      autoFollow をオンにすると、しばらく操作しないで歩いている間はプレイヤーの後ろへゆっくり戻る。
//   3. ピボットから右肩の方へずらし、向きの反対側へ distance 下がった所がカメラ(この線を「腕」と呼ぶ)。
//   4. 壁よけ: ピボット → カメラの腕の線にレイを飛ばし、壁に当たったらその手前までカメラを寄せる。
//      頭とカメラの間に壁が挟まらないので、プレイヤーが壁に隠れない。
//      (寄せるときは一瞬で、離れるときはゆっくり戻すと、ガクガクしない)
// =============================================================================
class ThirdPersonCamera
{
public:
	struct Settings
	{
		// 右肩のすぐ後ろ、頭より少し上から少し見下ろす、近い肩越しカメラ。
		// 背中から腰までが大きく映り、プレイヤーは画面の左寄り、右側に進む先(暗い部屋)が大きく見える。
		// すぐ後ろにいる近さと視界の狭さで、「見えない所に何かいるかもしれない」怖さを出す。
		float distance = 1.1f;          // プレイヤーからカメラまでの距離
		float shoulderOffset = 0.5f;    // 右肩へずらす量(0 で真後ろ)
		float pivotRaise = -0.25f;      // 回転の中心を目の高さからどれだけ上げるか(マイナス = 肩の高さ。頭が画面の上の方に映る)
		float pitchMinDeg = -40.0f;     // 見上げられる角度
		float pitchMaxDeg = 50.0f;      // 見下ろせる角度
		float defaultPitchDeg = 6.0f;   // 最初の上下の角度(ほんの少し見下ろす)
		float mouseSensitivity = 0.0025f; // マウス 1 ピクセルで回る角度(ラジアン)
		float stickSpeed = 2.6f;        // 右スティックをいっぱいに倒したとき 1 秒に回る角度(ラジアン)
		bool autoFollow = false;        // 操作しないとプレイヤーの後ろへ戻る(最初はオフ)
		float autoFollowDelay = 1.5f;   // 最後に操作してから戻り始めるまでの秒数
		float autoFollowRate = 1.2f;    // 戻る速さ(大きいほど早い)
		float wallMargin = 0.25f;       // 壁からカメラを離す距離
		float pivotFollowRate = 14.0f;  // ピボットがプレイヤーに追いつく速さ(揺れをおさえる)
		float distanceReturnRate = 4.0f;// 壁よけで寄った後、元の距離へ戻る速さ
		float swingRate = 7.0f;         // クイックターンのとき、カメラがプレイヤーの後ろへ回り込む速さ
		// 銃を構えている間は、肩へもう少し寄って、狙う先を大きく見せる
		float aimDistance = 0.7f;       // 構えているときの距離
		float aimShoulderOffset = 0.45f;// 構えているときに右肩へずらす量
		float aimSensitivityScale = 0.6f; // 構えているときの視点を回す速さ(1 = いつもと同じ。小さいほど狙いやすい)
		float aimBlendRate = 10.0f;     // 構える・下ろすときに、カメラが寄る・戻る速さ
		// 撃ったときに視点が跳ね上がる動き(ばね: すばやく上がり、少し行き過ぎて戻る)
		float kickFrequency = 3.0f;     // 1 秒に揺れる回数(大きいほど速く戻る)
		float kickDamping = 0.6f;       // 揺れの収まりやすさ(0〜1)
		float kickSideShare = 0.35f;    // 跳ね上がりに対して、左右へぶれる量の上限(撃つたびにランダム)
	};

	// 撃ったときの反動: 見る向きを一瞬だけ上へ跳ね上げる(左右にも少しぶれる。すぐに元の向きへ戻り、狙いはずれない)
	void Kick(float pitchRadians);

	// 銃を構えているか(毎フレーム、Update の前に渡す)。構えている間は肩へ寄る
	void SetAiming(bool aiming) { m_Aiming = aiming; }
	// 構えの度合い(0 = いつもの位置、1 = 肩へ寄った位置)
	float GetAimWeight() const { return m_AimWeight; }

	// カメラの左右の向きを yaw へなめらかに回す(クイックターンで、振り向いた先を見せる)。
	// マウスやスティックで動かしたら、そこで止める
	void SwingTo(float yaw);
	bool IsSwinging() const { return m_Swinging; }

	// プレイヤーの後ろ(向いている方向)にカメラを置き直す
	void Reset(const DirectX::SimpleMath::Vector3& eyePosition, float playerYaw);

	// lookDelta: このフレームに回す量(x = 左右、y = 上下。ラジアン)
	// playerMoving: プレイヤーが歩いているか(自動追従は歩いている間だけ)
	void Update(float deltaTime,
		const DirectX::SimpleMath::Vector2& lookDelta,
		const DirectX::SimpleMath::Vector3& eyePosition,
		float playerYaw,
		bool playerMoving,
		const CollisionWorld& world);

	void Apply(Camera& camera) const;

	// プレイヤーに渡す移動の前方向(カメラの向きを水平にしたもの)
	DirectX::SimpleMath::Vector3 GetMoveForward() const;

	Settings& GetSettings() { return m_Settings; }
	const Settings& GetSettings() const { return m_Settings; }
	float GetYaw() const { return m_Yaw; }
	float GetPitch() const { return m_Pitch; }
	float GetCurrentDistance() const { return m_CurrentDistance; } // ピボットからカメラまで(腕の長さ)
	bool IsPulledIn() const { return m_PulledIn; }
	const DirectX::SimpleMath::Vector3& GetEye() const { return m_Eye; }
	const DirectX::SimpleMath::Vector3& GetPivot() const { return m_Pivot; }

private:
	Settings m_Settings;
	float m_Yaw = 0.0f;   // 0 で +z の方を見る
	float m_Pitch = 0.0f; // + で見下ろす
	float m_IdleTime = 0.0f; // カメラを操作していない時間
	bool m_Aiming = false;
	float m_AimWeight = 0.0f;
	RecoilSpring m_KickPitch;  // 反動で跳ね上がっている角度(ラジアン、上が +)
	RecoilSpring m_KickYaw;    // 反動で左右へぶれている角度(ラジアン、右が +)
	unsigned int m_KickSeed = 12345u; // 左右のぶれの向きを決める乱数
	bool m_Swinging = false;   // SwingTo で回っている途中
	float m_SwingYaw = 0.0f;   // SwingTo で向かう向き
	DirectX::SimpleMath::Vector3 m_Pivot{ 0.0f, 1.6f, 0.0f };
	float m_CurrentDistance = 3.2f;
	bool m_PulledIn = false; // 壁よけで寄っている
	DirectX::SimpleMath::Vector3 m_Eye{ 0.0f, 3.0f, -3.0f };
	DirectX::SimpleMath::Vector3 m_Target{ 0.0f, 1.5f, 0.0f };
};
