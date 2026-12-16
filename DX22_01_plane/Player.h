#pragma once

#include <SimpleMath.h>
#include <vector>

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
//   旋回(その場で向き直る・クイックターン)を始める/進める →
//   向きを変える → 速度を決める → 当たり判定つきで動く → 動きの状態を決める
//
// 動き: 押した方向へすぐ進み、体はそちらへ素早く向く(1 秒に回れる角度に上限がある)。
// 止まったままカメラを大きく回すと、足を踏み替えて体をカメラの方へ向き直す
// (その途中でも、移動の入力が来たらすぐ歩き出す)。
// =============================================================================
class Player : public GameObject
{
public:
	// 調整用の数値。ImGui のプレイヤーウィンドウから変えられる。
	struct Settings
	{
		// 歩く速さ(1 秒に進む距離)。歩きのアニメーション(1 秒に約 1.66m 進む)とほぼ同じ速さにして、
		// せかせかしない、一歩ずつ確かめるような歩きにする
		float walkSpeed = 1.8f;
		// 走る速さ。走りのアニメーション(1 秒に約 3.1m 進む)を少し速めに再生して自然に見える範囲。
		// 追いかけてくる敵(3.5)より少し速く、走れば振り切れる
		float runSpeed = 4.0f;
		// しゃがみ歩きの速さ。しゃがみ歩きのアニメーション(1 秒に約 1.4m 進む)を少しゆっくり再生して、
		// 足音を立てないよう、一歩ずつそっと進む
		float crouchSpeed = 1.2f;
		// ---- 動きの重さ ----
		// 押したらすぐ動き出し、離したらすぐ止まる(重すぎると「思った所へ行けない」操作になる)
		float acceleration = 10.0f;  // 大きいほど早く目標の速さになる(動き出すとき。10 で約 0.3 秒)
		float deceleration = 14.0f;  // 大きいほど早く止まる
		float turnSpeed = 14.0f;     // 大きいほど早く進む方向を向く
		// 1 秒に向きを変えられる角度の上限(度)。走っているときは少しだけ小回りが利かない
		float maxTurnSpeedWalkDeg = 720.0f;
		float maxTurnSpeedRunDeg = 540.0f;
		// true: 体の正面へ進む(入力の方向へ横滑りしない)。入力が体の正面からずれているほど遅くなり、
		//       大きく向きを変えるときは、弧を描くか、いったん足が止まってから向き直る(重いが、思った方へ進みにくい)
		// false: 押した方向へすぐ進み、体はそちらへ素早く向く(今どきの三人称アクションと同じ操作)
		bool moveAlongFacing = false;

		// ---- その場で向きを変える(足を踏み替える) ----
		// 止まっているとき、カメラを大きく回したら、旋回のアニメーションで体をカメラの方へ向き直す
		bool turnInPlace = true;
		// 止まっているときに、体の正面から大きくずれた方向へ移動の入力をしたら、旋回のアニメーションが
		// 終わってから歩き出す(false なら待たずにすぐ歩き出す。旋回の間は動けないので、操作が重く感じる)
		bool turnInPlaceOnMove = false;
		float turnInPlaceMinDeg = 60.0f;
		float turnInPlaceRate = 2.4f;   // 旋回のアニメーションの再生速度(1 = そのまま。約 175 度に 1.6 秒 → 2.4 で約 0.7 秒)
		float turnExitDeg = 35.0f;      // 残りがこの角度より小さく、移動の入力があれば、歩き出しへつなぐ

		// ---- クイックターン(後ろへの入力 + 走るボタンを押す) ----
		bool quickTurn = true;
		float quickTurnMinDeg = 120.0f; // 入力が体の正面からこれ以上後ろなら「後ろへの入力」とみなす
		float quickTurnRate = 1.5f;     // クイックターンのアニメーションの再生速度(1 = 0.67 秒で 180 度 → 1.5 で約 0.45 秒)
		// 止まっているときに大きく向きを変える入力が来てから、旋回を始めるまでの猶予(秒)。
		// この間に走るボタンを押せばクイックターンになる(「後ろ」と「走る」をほぼ同時に押したとき)
		float turnInputBuffer = 0.1f;

		// ---- 銃を構える(右クリック / LT を押している間)----
		// 構えている間は体がカメラの向きを向き、入力の方向へそのまま歩く(後ろ歩き・横歩き)。走れない
		// 構えたまま歩く速さ。前・横・後ろで変える(狙いながらなので、後ろへはゆっくり下がる)。
		// 構えて歩くアニメーション(前 2.7、横 2.2〜2.5、後ろ 1.5 m/s)を 0.55〜0.6 倍くらいで再生する速さ
		float aimWalkSpeed = 1.5f;      // 前へ
		float aimWalkSpeedSide = 1.3f;  // 横へ
		float aimWalkSpeedBack = 0.9f;  // 後ろへ
		// 走っている途中で構えたとき、構えて歩く速さまで落とす速さ(大きいほど早い)。
		// ふつうの止まる速さ(deceleration)より大きくして、足を踏ん張ってすぐ止まる(走ったまま狙わない)
		float aimBrake = 30.0f;
		float aimTurnRate = 16.0f;      // 歩いているとき、体がカメラの向きへ向く速さ(大きいほど早い)
		// 立ち止まって構えている間は、狙う向きが体の正面から aimHoldDeg に収まるうちは足を動かさず、
		// 上半身のひねりだけで狙う。はみ出したら足を踏み替えて、体ごとカメラの方へ向き直る
		bool aimPlantFeet = true;
		float aimHoldDeg = 25.0f;
		float aimStepTurnRate = 8.0f;        // 踏み替えて向き直る速さ(大きいほど早い)
		float aimStepMaxTurnSpeedDeg = 450.0f; // そのとき 1 秒に回れる角度の上限
		float aimStepDoneDeg = 3.0f;         // 残りがこの角度になったら、向き直りをやめる

		// ---- 銃を出す・しまう(Q)----
		// 出す: 空いている右手を右太もものホルスターへ下ろす → 銃を抜く → 低く構える。
		// しまうはその逆。時刻は「出す」向きで、進み(0 = しまっている、1 = 手に持っている)。
		// 途中でもう一度押すと、そこから引き返す。出し入れの途中は構えられない。
		// ペンライトは左手(か胸のポーチ)なので、銃を出し入れしても消えない
		float swapSeconds = 0.6f;   // 出し入れにかかる時間(秒)
		float swapGunAt = 0.4f;     // 銃をホルスターから抜く(しまうときは、ここでホルスターに入る)

		// ---- ペンライトを出す・しまう(F / Y で手動、明るさで自動)----
		// 出す: 左手を胸のポーチへ伸ばしてペンライトを抜く → 肩の高さへ上げて点ける。しまうはその逆(先に消す)。
		// 時刻は「出す」向きで、進み(0 = ポーチの中、1 = 左手に持っている)。
		// 構えている間・リロードの途中は動かさず、終わってから出し入れする。出し入れの途中は構えない
		float lightSwapSeconds = 0.7f; // 出し入れにかかる時間(秒)
		float lightAttachAt = 0.45f;   // ペンライトがポーチから抜ける(しまうときは、ここでポーチに入る)
		float lightOnAt = 0.9f;        // 出すとき、ここで点ける
		// 自動: 「見えやすさ」(Game が渡す。立っている所と、向いている先の部屋の明るさのうち一番暗いもの。
		// 自分のライトは入らない)で決める。明るくてライトがいらない所ではしまい、見えづらい・見えない所では出す:
		//   lightDarkBelow より暗い(見えづらい)が lightDrawDelay 秒続いたら出す(すぐ出す)
		//   lightBrightAbove より明るい(ライトがいらない)が lightStowDelay 秒続いたらしまう(明るい所に落ち着いてから)
		// 2 つの値の間(炎の揺らぎなど)では今のまま、待っている時間も進めない。
		// F で切り替えたら、次に見えやすさが変わるまで、手で決めた方を守る。
		// (明かりのない部屋は 0.16 くらい、明かりの下は 0.45〜0.7 くらい、明かりの届く端は 0.25〜0.4 くらい)
		bool autoLight = true;
		float lightDarkBelow = 0.34f;
		float lightBrightAbove = 0.42f;
		float lightDrawDelay = 0.3f;
		float lightStowDelay = 3.0f;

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
	// しゃがみたいか(ボタンで切り替えた状態。高さはこれに向かって少しずつ変わる)
	bool WantsCrouch() const { return m_WantsCrouch; }

	// ---- 銃を出す・しまう(Q キー / 十字キーの上) ----
	// 右手は、銃をしまっている間は空いている。銃を出すと、ペンライトを左手に持っている間は右手だけで持ち
	// (構えたら、ペンライトを握った左のこぶしを右手首の下に添える)、ペンライトをしまっている間は両手で持つ。
	enum class Equipment
	{
		Unarmed, // 銃は右太もものホルスターの中(右手は空いている)
		Gun,     // 銃を手に持っている
	};
	// 出し入れの途中は、出し入れした先(これからの状態)を返す
	Equipment GetEquipment() const { return m_Equipment; }
	// 出し入れの動きなしで、すぐにその状態にする
	void SetEquipment(Equipment equipment)
	{
		m_Equipment = equipment;
		m_SwapPosition = equipment == Equipment::Gun ? 1.0f : 0.0f;
	}
	// 出し入れの進み(0 = しまっている、1 = 銃を手に持っている。途中は出し入れの動きの途中)
	float GetSwapPosition() const { return m_SwapPosition; }
	bool IsSwapping() const { return m_SwapPosition != (m_Equipment == Equipment::Gun ? 1.0f : 0.0f); }
	// 銃を手に持っているか(ホルスターから抜いた後。撃つ・リロードは、これが true で出し入れしていないとき)
	bool IsGunInHand() const { return m_SwapPosition > m_Settings.swapGunAt; }
	// false にすると出し入れしない(リロードの途中など)
	void SetSwapAllowed(bool allowed) { m_SwapAllowed = allowed; }

	// ---- 懐中電灯(ペンライト。F キー / Y ボタンで出す・しまう。暗い所では自動で出す) ----
	// 出している間は点いている。周りが見えるが、敵からも見つかりやすくなる。
	// 左手に持つので、銃を持っていても使える。しまうと左手が空き、銃を両手で持てる
	bool IsFlashlightOn() const { return m_LightOut && m_LightPosition >= m_Settings.lightOnAt; }
	// 出し入れの動きなしで、すぐに出した(点けた)・しまった状態にする
	void SetFlashlightOn(bool on)
	{
		m_LightOut = on;
		m_LightPosition = on ? 1.0f : 0.0f;
	}
	// 出しているか(出し入れの途中は、出し入れした先)
	bool IsLightOut() const { return m_LightOut; }
	// 出し入れの進み(0 = ポーチの中、1 = 左手に持っている)
	float GetLightPosition() const { return m_LightPosition; }
	bool IsLightSwapping() const { return m_LightPosition != (m_LightOut ? 1.0f : 0.0f); }
	// false にすると出し入れを進めない(リロードの途中など。終わってから続ける)
	void SetLightSwapAllowed(bool allowed) { m_LightSwapAllowed = allowed; }
	// 見えやすさ(立っている所と向いている先の部屋の明るさの一番暗いもの。Game が毎フレーム渡す。自動で出す・しまうのに使う)
	void SetRoomBrightness(float brightness) { m_RoomBrightness = brightness; }
	float GetRoomBrightness() const { return m_RoomBrightness; }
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

	// ---- 向きを変える動き(その場で旋回・クイックターン) ----
	// 旋回のアニメーションの「時間 → 回った角度」(ラジアン、+ = 右回り)。
	// 体の向きをこの角度どおりに回すので、足の踏み替えと体の向きがずれない。
	struct TurnCurve
	{
		float duration = 0.0f;       // アニメーションの長さ(秒、再生速度 1 のとき)
		std::vector<float> yaw;      // 0 秒から duration 秒までを等間隔に区切った各点での角度
		bool IsValid() const { return duration > 0.0f && yaw.size() >= 2; }
		float Sample(float time) const;
		float Total() const { return yaw.empty() ? 0.0f : yaw.back(); }
	};
	enum class TurnKind
	{
		None,
		Left,  // その場で左へ
		Right, // その場で右へ
		Quick, // クイックターン
	};
	// 今の旋回の様子(アニメーションを合わせるのに使う)
	struct TurnState
	{
		TurnKind kind = TurnKind::None;
		float time = 0.0f;       // アニメーションの何秒目か
		float rate = 1.0f;       // アニメーションの再生速度
		int serial = 0;          // 旋回を始めるたびに 1 増える(新しい旋回が始まったかを見分ける)
		float startYaw = 0.0f;   // 始めたときの向き
		float angle = 0.0f;      // 回りたい角度(+ = 右回り)
		// 移動の入力で始めた旋回か(false = 止まっているとき、カメラの向きへ体を向け直す旋回)。
		// 入力で振り向いたときは、カメラも振り向いた先へ回り込む(回り込まないと、またカメラの方へ向き直ってしまう)
		bool fromInput = false;
	};
	// 旋回のアニメーションを渡す(読み込んだ後に 1 回)。渡さなければ、旋回せずになめらかに向く
	void SetTurnCurves(const TurnCurve& left, const TurnCurve& right, const TurnCurve& quick);
	const TurnState& GetTurn() const { return m_Turn; }
	bool IsTurning() const { return m_Turn.kind != TurnKind::None; }
	// その場で angle(ラジアン、+ = 右回り)だけ向きを変える。止まっていて、旋回中でないときだけ。
	// 始められたら true
	bool RequestTurnInPlace(float angle);

	// ---- 銃を構える ----
	// 銃を持っていて、構えるボタンを押していて、立って地面にいる間だけ構える
	bool IsAiming() const { return m_Aiming; }
	// 構えたまま、体から見て direction(x = 右、y = 前、長さ 1)の向きへ歩くときの速さ
	float AimWalkSpeedToward(const DirectX::SimpleMath::Vector2& direction) const;
	// 構えたまま立ち止まって、足を踏み替えて向き直っている速さ(ラジアン/秒、+ = 右回り。ほかのときは 0)
	float GetAimStepTurnSpeed() const { return m_AimStepTurnSpeed; }
	// false にすると構えない(デバッグ画面でマウスカーソルを出している間など)
	void SetAimAllowed(bool allowed) { m_AimAllowed = allowed; }

	// 体のカプセル(動きの状態で色が変わる)と、向いている方向の線を描く
	void AddDebugShapes(DebugDraw& debugDraw) const;

private:
	// 1 フレーム分の入力をまとめたもの
	struct InputState
	{
		DirectX::SimpleMath::Vector2 move{ 0.0f, 0.0f }; // x = 左右、y = 前後(長さ 1 以下)
		bool run = false;              // 走るボタンを押している
		bool runTrigger = false;       // 走るボタンを押した瞬間(クイックターン)
		bool aim = false;              // 構えるボタンを押している
		bool crouchToggle = false;     // しゃがむボタンを押した瞬間
		bool flashlightToggle = false; // 懐中電灯のボタンを押した瞬間
		bool equipmentToggle = false;  // 持ち替えのボタンを押した瞬間
	};

	InputState ReadInput() const;
	// しゃがむ・立つときに、身長を少しずつ変える
	void UpdateHeight(float deltaTime);
	// ペンライトを出す・しまう(手で切り替え・明るさで自動)と、出し入れの進み
	void UpdateLight(bool toggle);
	// 速さや接地から、今の動きの状態(MoveState)を決める
	void UpdateMoveState(bool runRequested);
	// 旋回を始める(curve がなければ false)
	bool StartTurn(TurnKind kind, float angle, bool fromInput);
	// 旋回中の向きを進める。終わったら TurnKind::None に戻す
	void UpdateTurn(float deltaTime);
	const TurnCurve& CurveFor(TurnKind kind) const;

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
	bool m_LightOut = true;         // ペンライトを出しているか(最初は出して点けた状態で始まる)
	float m_LightPosition = 1.0f;   // 出し入れの進み(0 = ポーチの中、1 = 左手に持っている)
	bool m_LightSwapAllowed = true;
	float m_RoomBrightness = -1.0f; // 部屋の明るさ(まだ受け取っていなければ -1)
	int m_DarkState = -1;           // 自動の判定: -1 = まだ決めていない、0 = 明るい所、1 = 暗い所
	float m_DarkTimer = 0.0f;       // 判定と違う明るさが続いている時間
	DirectX::SimpleMath::Vector3 m_HeldLightPosition{ 0.0f, 0.0f, 0.0f }; // 手に持ったライトのレンズ
	DirectX::SimpleMath::Vector3 m_HeldLightDirection{ 0.0f, 0.0f, 1.0f }; // 手に持ったライトの光の向き
	bool m_HasHeldLight = false;
	Equipment m_Equipment = Equipment::Unarmed; // 最初は銃をしまっている(ライトだけ)
	float m_SwapPosition = 0.0f;  // 銃の出し入れの進み(0 = しまっている、1 = 手に持っている)
	bool m_SwapAllowed = true;
	MoveState m_MoveState = MoveState::Idle;

	TurnCurve m_TurnLeftCurve;
	TurnCurve m_TurnRightCurve;
	TurnCurve m_QuickTurnCurve;
	TurnState m_Turn;
	float m_TurnInputTime = 0.0f; // 止まったまま、大きく向きを変える入力が続いている時間
	bool m_Aiming = false;
	bool m_AimAllowed = true;
	bool m_AimStepping = false;     // 構えたまま、足を踏み替えて向き直っている途中
	float m_AimStepTurnSpeed = 0.0f;
};