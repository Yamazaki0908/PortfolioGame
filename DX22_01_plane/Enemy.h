#pragma once

#include <SimpleMath.h>
#include <deque>
#include <string>
#include <vector>

#include "Collision.h"
#include "EnemyPerception.h"
#include "GameObject.h"
#include "WaypointGraph.h"

class DebugDraw;
class Player;
class SceneLighting;

// =============================================================================
// 敵
//
// 毎フレームの流れ(Update):
//   1. 知覚   … EnemyPerception でプレイヤーの見えやすさ(score)を出す
//   2. 警戒度 … score を警戒度(0〜1)にためる。見えないとゆっくり下がる
//   3. 状態遷移(FSM)… 警戒度や「見失ってからの時間」で状態を切り替える
//   4. 移動   … 状態が決めた目的地へ、A* の経路に沿って歩く
//
// 状態の流れ:
//   Patrol(巡回)─警戒度 0.25→ Alert(気配の方を向く)
//     ─0.6→ Investigate(気配のした場所を調べに行く)─1.0→ Chase(追いかける)
//     ─2 秒見失う→ Lost(最後に見た場所を探す)─見つからない→ Patrol
//   撃たれたら(どの状態からでも):
//     体力が残っている → Stagger(ひるんでのけぞる)→ Chase(撃った相手を追う)
//     体力が 0         → Down(倒れる)─しばらくして起き上がる→ Lost(撃たれた場所を探す)
//
// Transform.position は足元の位置。
// =============================================================================
class Enemy : public GameObject
{
public:
	struct Settings
	{
		// --- 移動 ---
		float walkSpeed = 2.0f;        // 巡回の速さ(1 秒に進む距離)
		float investigateSpeed = 2.2f; // 調べに行く速さ
		float searchSpeed = 2.6f;      // 見失った場所へ向かう速さ
		float chaseSpeed = 3.5f;       // 追いかける速さ(プレイヤーの歩き 1.8 より速く、走り 4.0 より遅い)
		float acceleration = 10.0f;    // 大きいほど早く目標の速さになる
		float turnSpeed = 8.0f;        // 大きいほど早く向きを変える
		float gravity = 20.0f;
		float radius = 0.4f;
		float height = 1.8f;
		float arriveDistance = 0.3f;   // 目的地にこの距離まで近づいたら到着
		float repathInterval = 0.5f;   // 追いかけ中、経路を探し直す間隔(秒)
		float patrolWait = 1.5f;       // 巡回の各地点で立ち止まる時間(秒)

		// --- 警戒度 ---
		float suspicionGain = 1.2f;         // score 1 を 1 秒見続けたときに上がる量
		float suspicionDecay = 0.12f;       // 何も見えないとき 1 秒に下がる量
		float alertThreshold = 0.25f;       // これ以上で Alert
		float investigateThreshold = 0.6f;  // これ以上で Investigate
		float lightOnlyCap = 0.7f;          // 光だけが見えたときは、ここまでしか上がらない(追われはしない)

		// --- 状態ごとの時間・距離 ---
		float alertMinTime = 1.0f;     // Alert になったら最低これだけは止まって様子を見る
		float lookAroundTime = 3.0f;   // 調べた場所で見回す時間
		float searchTime = 5.0f;       // 見失った場所で探す時間
		float loseSightTime = 2.0f;    // 追いかけ中、これだけ見えなかったら見失う
		float catchDistance = 0.9f;    // この距離まで近づいたら捕まえる

		// --- 撃たれたとき ---
		int maxHealth = 5;             // 体力(体に当たると 1、頭に当たると 3 減る)
		float staggerTime = 0.6f;      // ひるんで止まっている時間(秒)
		float headStaggerScale = 1.6f; // 頭に当たったときは、ひるむ時間とのけぞりがこの倍
		float staggerLeanDeg = 18.0f;  // ひるんだとき、後ろへのけぞる角度
		float knockbackSpeed = 2.0f;   // 撃たれた向きへ押される速さ(m/秒。すぐに止まる)
		float fallTime = 0.55f;        // 倒れきるまでの時間(秒)
		float downTime = 10.0f;        // 倒れてから起き上がり始めるまで(秒)。0 以下なら起き上がらない
		float getUpTime = 1.5f;        // 起き上がるのにかかる時間(秒)
	};

	enum class State
	{
		Patrol,      // 巡回(何も気づいていない)
		Alert,       // 何かに気づいた。止まって気配の方を向く
		Investigate, // 気配のした場所まで調べに行く
		Chase,       // プレイヤーをはっきり見つけて追いかける
		Lost,        // 追いかけていたが見失った。最後に見た場所を探す
		Stagger,     // 撃たれてひるんでいる(止まってのけぞる)
		Down,        // 撃たれて倒れている(何も見ず、捕まえない)。しばらくすると起き上がる
	};

	enum class MoveStatus
	{
		Idle,
		Moving,
		Arrived,
		NoPath,
	};

	// 状態が切り替わった記録(ImGui に表示する)
	struct TransitionRecord
	{
		float time = 0.0f;      // ゲーム開始からの秒数
		State from = State::Patrol;
		State to = State::Patrol;
		std::string reason;     // なぜ切り替わったか
	};

	Enemy(const CollisionWorld* world, const WaypointGraph* graph,
		const DirectX::SimpleMath::Vector3& spawnPosition);

	void Init() override;
	void Update() override;

	// 見張る相手と、明るさの計算に使うライト
	void SetTargets(const Player* player, const SceneLighting* lighting);
	void SetPatrolRoute(const std::vector<DirectX::SimpleMath::Vector3>& points);
	void Respawn();

	// 視覚以外の刺激(11/26 からの音の仕組みはここを呼ぶ)。
	// position に何かあったと覚え、警戒度を strength だけ上げる。
	void ReportStimulus(const DirectX::SimpleMath::Vector3& position, float strength);

	// 弾が当たった。shooterPosition = 撃った人の足元、direction = 弾の飛んだ向き。
	// 体力を減らし、ひるむか倒れる。撃った人の場所はわかる(追いかけてくる)。
	// 倒れたら true を返す
	bool TakeHit(const DirectX::SimpleMath::Vector3& shooterPosition,
		const DirectX::SimpleMath::Vector3& direction, int damage, bool head);
	// 弾が当たるか(倒れている間は当たらない)
	bool IsShootable() const { return m_State != State::Down; }
	// 弾の当たり判定に使う体の形
	Capsule GetHitCapsule() const;
	int GetHealth() const { return m_Health; }
	// 体が倒れている角度(ラジアン。0 = 立っている、+π/2 = あおむけ、-π/2 = うつぶせ)。見た目に使う。
	// 弾の飛んだ向きへ倒れる(前から撃たれたら後ろへ、背中を撃たれたら前へ)
	float GetBodyTilt() const { return m_Tilt; }

	// ---- デバッグ用 ----
	void ForceState(State state, const std::string& reason);
	// その場所へ移して yaw の向きに立たせる(撃つ練習用に、プレイヤーの前へ呼ぶ)。
	// AI は止める(撃たれたときの動きだけはする)。SetAIEnabled(true) で元に戻る
	void PlaceAt(const DirectX::SimpleMath::Vector3& position, float yaw);
	void SetAIEnabled(bool enabled);
	bool IsAIEnabled() const { return m_AIEnabled; }

	Settings& GetSettings() { return m_Settings; }
	const Settings& GetSettings() const { return m_Settings; }
	EnemyPerception::Settings& GetPerceptionSettings() { return m_PerceptionSettings; }
	WaypointGraph::Agent GetAgent() const;

	State GetState() const { return m_State; }
	float GetStateTime() const { return m_StateTime; }
	MoveStatus GetMoveStatus() const { return m_MoveStatus; }
	static const char* GetStateName(State state);
	static const char* GetMoveStatusName(MoveStatus status);

	const EnemyPerception::SightResult& GetSight() const { return m_Sight; }
	float GetSuspicion() const { return m_Suspicion; }
	bool HasLastKnownPosition() const { return m_HasLastKnown; }
	const DirectX::SimpleMath::Vector3& GetLastKnownPosition() const { return m_LastKnownPosition; }
	float GetTimeSinceSeen() const { return m_TimeSinceSeen; }
	int GetCatchCount() const { return m_CatchCount; }
	bool IsTouchingPlayer() const { return m_TouchingPlayer; }
	const std::deque<TransitionRecord>& GetTransitionLog() const { return m_TransitionLog; }

	const std::vector<DirectX::SimpleMath::Vector3>& GetPath() const { return m_Path; }
	std::size_t GetPathIndex() const { return m_PathIndex; }
	float GetRemainingPathLength() const;
	float GetHorizontalSpeed() const;
	DirectX::SimpleMath::Vector3 GetEyePosition() const;
	DirectX::SimpleMath::Vector3 GetFacing() const;

	void AddDebugShapes(DebugDraw& debugDraw, bool showPath, bool showVision) const;

private:
	// ---- 毎フレームの処理(Update から順に呼ぶ) ----
	void UpdatePerception(float deltaTime);
	void UpdateStateMachine(float deltaTime);
	void FollowPath(float deltaTime);

	// ---- 状態遷移 ----
	void ChangeState(State next, const std::string& reason);
	void EnterState(State state);
	void UpdatePatrol(float deltaTime);
	void UpdateAlert(float deltaTime);
	void UpdateInvestigate(float deltaTime);
	void UpdateChase(float deltaTime);
	void UpdateLost(float deltaTime);
	void UpdateStagger(float deltaTime);
	void UpdateDown(float deltaTime);
	void ReturnToPatrol(const std::string& reason);
	// 状態とその経過時間から、体の傾き(m_Tilt)を決める
	void UpdateTilt();
	float GetStaggerDuration() const;

	// その場で左右を見回す。見回し終わったら true を返す。
	bool UpdateLookAround(float deltaTime, float duration);
	void StartLookAround();
	void FaceTowards(const DirectX::SimpleMath::Vector3& point);

	// ---- 移動 ----
	bool MoveTo(const DirectX::SimpleMath::Vector3& target);
	void StopMoving();
	void UpdateStuckCheck(float deltaTime);
	float GetCurrentMaxSpeed() const;

	const CollisionWorld* m_World = nullptr;
	const WaypointGraph* m_Graph = nullptr;
	const Player* m_Player = nullptr;
	const SceneLighting* m_Lighting = nullptr;
	Settings m_Settings;
	EnemyPerception::Settings m_PerceptionSettings;
	DirectX::SimpleMath::Vector3 m_SpawnPosition;
	DirectX::SimpleMath::Vector3 m_Velocity{ 0.0f, 0.0f, 0.0f };
	float m_Time = 0.0f; // ゲーム開始からの秒数(記録用)

	// ---- 知覚と警戒度 ----
	bool m_AIEnabled = true;
	EnemyPerception::SightResult m_Sight;
	float m_Suspicion = 0.0f;               // 警戒度 0〜1
	bool m_HasLastKnown = false;
	DirectX::SimpleMath::Vector3 m_LastKnownPosition{ 0.0f, 0.0f, 0.0f }; // 最後に何かを感じた場所
	float m_TimeSinceSeen = 999.0f;         // プレイヤーの体を最後に見てからの秒数
	int m_CatchCount = 0;
	bool m_TouchingPlayer = false;

	// ---- 撃たれたとき ----
	int m_Health = 5;
	bool m_HeadHit = false;   // 最後に当たったのが頭か(ひるみを大きくする)
	float m_Tilt = 0.0f;      // 体が倒れている角度(ラジアン。+ = 後ろ、- = 前)
	float m_TiltSign = 1.0f;  // 最後に撃たれたとき、どちらへ倒れるか(+1 = 後ろ、-1 = 前)
	float m_TiltStart = 0.0f; // 今の状態に入ったときの傾き(ひるみ中に倒れても、傾きが飛ばない)

	// ---- 状態 ----
	State m_State = State::Patrol;
	float m_StateTime = 0.0f;               // 今の状態になってからの秒数
	std::deque<TransitionRecord> m_TransitionLog; // 新しい順
	DirectX::SimpleMath::Vector3 m_InvestigateTarget{ 0.0f, 0.0f, 0.0f };
	bool m_LookingAround = false;
	float m_LookTimer = 0.0f;
	float m_LookBaseYaw = 0.0f;
	bool m_HasDesiredYaw = false;           // 止まっているときに向きたい方向があるか
	float m_DesiredYaw = 0.0f;

	// ---- 経路 ----
	MoveStatus m_MoveStatus = MoveStatus::Idle;
	std::vector<DirectX::SimpleMath::Vector3> m_Path;
	std::size_t m_PathIndex = 0;
	DirectX::SimpleMath::Vector3 m_Destination{ 0.0f, 0.0f, 0.0f };
	std::vector<DirectX::SimpleMath::Vector3> m_PatrolRoute;
	std::size_t m_PatrolIndex = 0;
	float m_WaitTimer = 0.0f;
	float m_RepathTimer = 0.0f;

	// 引っかかり検出: 歩いているはずなのにほとんど進んでいなければ、経路を探し直す
	DirectX::SimpleMath::Vector3 m_StuckCheckPosition{ 0.0f, 0.0f, 0.0f };
	float m_StuckTimer = 0.0f;
	int m_StuckRetries = 0;
};
