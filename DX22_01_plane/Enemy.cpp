#include "Enemy.h"

#include <algorithm>
#include <cmath>
#include <cstdio>

#include "DebugDraw.h"
#include "Player.h"

using DirectX::SimpleMath::Color;
using DirectX::SimpleMath::Vector2;
using DirectX::SimpleMath::Vector3;

namespace
{
	// Application は Update を 60Hz 固定で呼ぶ
	constexpr float kDeltaTime = 1.0f / 60.0f;

	constexpr float kPi = 3.14159265359f;
	constexpr float kMovingSpeed = 0.1f;     // これより遅ければ「止まっている」
	constexpr float kMaxFallSpeed = 30.0f;
	constexpr float kRespawnHeight = -20.0f;
	constexpr float kStuckTime = 1.0f;       // この秒数ほとんど進まなければ引っかかり
	constexpr float kStuckDistance = 0.15f;  // その間に進むべき距離
	constexpr int kMaxStuckRetries = 2;
	constexpr std::size_t kMaxTransitionLog = 10;
	constexpr float kLookAroundAngle = 75.0f * kPi / 180.0f; // 見回すときに左右へ振る角度
	constexpr float kRetargetDistance = 1.5f; // 調べる場所がこれ以上ずれたら経路を引き直す

	// rate に応じて、目標との差のうち今フレームで縮める割合(フレームレートに依存しない)
	float SmoothFactor(float rate, float deltaTime)
	{
		return 1.0f - std::exp(-rate * deltaTime);
	}

	// 角度を -π〜π にそろえる
	float WrapAngle(float angle)
	{
		while (angle > kPi) { angle -= 2.0f * kPi; }
		while (angle < -kPi) { angle += 2.0f * kPi; }
		return angle;
	}

	float HorizontalDistance(const Vector3& a, const Vector3& b)
	{
		return Vector2(b.x - a.x, b.z - a.z).Length();
	}

	// 状態ごとの色(カプセル、視界コーン、ImGui で共通)
	Color GetStateColor(Enemy::State state)
	{
		switch (state)
		{
		case Enemy::State::Patrol: return Color(0.3f, 0.9f, 0.3f, 1.0f);      // 緑
		case Enemy::State::Alert: return Color(1.0f, 0.9f, 0.2f, 1.0f);       // 黄
		case Enemy::State::Investigate: return Color(1.0f, 0.55f, 0.1f, 1.0f); // 橙
		case Enemy::State::Chase: return Color(1.0f, 0.15f, 0.15f, 1.0f);     // 赤
		case Enemy::State::Lost: return Color(0.75f, 0.35f, 1.0f, 1.0f);      // 紫
		case Enemy::State::Stagger: return Color(1.0f, 1.0f, 1.0f, 1.0f);     // 白
		case Enemy::State::Down: return Color(0.45f, 0.45f, 0.45f, 1.0f);     // 灰
		}
		return Color(1.0f, 1.0f, 1.0f, 1.0f);
	}

	// 状態遷移の理由。ImGui に表示するので UTF-8(u8"...")で書く
	std::string FormatReason(const char* format, float value)
	{
		char buffer[128];
		std::snprintf(buffer, sizeof(buffer), format, value);
		return buffer;
	}
}

// =============================================================================
// 初期化・設定
// =============================================================================

Enemy::Enemy(const CollisionWorld* world, const WaypointGraph* graph,
	const Vector3& spawnPosition)
	: m_World(world), m_Graph(graph), m_SpawnPosition(spawnPosition)
{
}

void Enemy::Init()
{
	Respawn();
}

void Enemy::SetTargets(const Player* player, const SceneLighting* lighting)
{
	m_Player = player;
	m_Lighting = lighting;
}

void Enemy::SetPatrolRoute(const std::vector<Vector3>& points)
{
	m_PatrolRoute = points;
	m_PatrolIndex = 0;
}

void Enemy::Respawn()
{
	m_Transform.position = m_SpawnPosition;
	m_Transform.rotation = Vector3(0.0f, 0.0f, 0.0f);
	m_Velocity = Vector3(0.0f, 0.0f, 0.0f);
	m_PatrolIndex = 0;
	m_WaitTimer = 0.0f;
	m_RepathTimer = 0.0f;
	m_Suspicion = 0.0f;
	m_HasLastKnown = false;
	m_TimeSinceSeen = 999.0f;
	m_TouchingPlayer = false;
	m_Health = m_Settings.maxHealth;
	m_HeadHit = false;
	m_Tilt = 0.0f;
	m_TiltStart = 0.0f;
	m_TiltSign = 1.0f;
	m_Sight = EnemyPerception::SightResult();
	m_State = State::Patrol;
	m_StateTime = 0.0f;
	m_LookingAround = false;
	m_HasDesiredYaw = false;
	StopMoving();
}

WaypointGraph::Agent Enemy::GetAgent() const
{
	WaypointGraph::Agent agent;
	agent.radius = m_Settings.radius;
	agent.height = m_Settings.height;
	return agent;
}

void Enemy::SetAIEnabled(bool enabled)
{
	m_AIEnabled = enabled;
	if (!enabled)
	{
		// 止めている間は何も見ず、その場に立つ
		StopMoving();
		m_Sight = EnemyPerception::SightResult();
		m_TouchingPlayer = false;
	}
}

// =============================================================================
// 毎フレームの更新
// =============================================================================

void Enemy::Update()
{
	if (m_World == nullptr)
	{
		return;
	}

	m_Time += kDeltaTime;
	if (m_AIEnabled)
	{
		if (m_State != State::Down)
		{
			UpdatePerception(kDeltaTime); // 1. 見る → 警戒度(倒れている間は何も見ない)
		}
		UpdateStateMachine(kDeltaTime); // 2. 状態を決める → 目的地
	}
	else if (m_State == State::Stagger || m_State == State::Down)
	{
		// AI を止めていても(撃つ練習の的)、撃たれたときの動き(ひるむ・倒れる・起き上がる)は進める
		UpdateStateMachine(kDeltaTime);
	}
	FollowPath(kDeltaTime);             // 3. 目的地へ歩く
	UpdateTilt();                       // 4. ひるみ・倒れたときの体の傾き

	if (m_Transform.position.y < kRespawnHeight)
	{
		Respawn();
	}
}

// -----------------------------------------------------------------------------
// 知覚 → 警戒度
// -----------------------------------------------------------------------------
void Enemy::UpdatePerception(float deltaTime)
{
	if (m_Player == nullptr)
	{
		return;
	}

	m_Sight = EnemyPerception::Evaluate(
		m_PerceptionSettings, *m_World, m_Lighting, *m_Player,
		GetEyePosition(), GetFacing());

	if (m_Sight.score > 0.0f)
	{
		// 見えている間、score に比例して警戒度がたまっていく。
		// 光だけが見えたときは lightOnlyCap で頭打ちにする
		// (調べには来るが、それだけで追いかけてはこない)。
		const float cap = m_Sight.bodySeen ? 1.0f : m_Settings.lightOnlyCap;
		if (m_Suspicion < cap)
		{
			m_Suspicion = (std::min)(cap,
				m_Suspicion + m_Sight.score * m_Settings.suspicionGain * deltaTime);
		}
		m_LastKnownPosition = m_Sight.seenPosition;
		m_HasLastKnown = true;
	}
	else if (m_State != State::Chase)
	{
		// 何も見えなければゆっくり下がる(追いかけ中は下げない)
		m_Suspicion = (std::max)(0.0f, m_Suspicion - m_Settings.suspicionDecay * deltaTime);
	}

	if (m_Sight.bodySeen)
	{
		m_TimeSinceSeen = 0.0f;
	}
	else
	{
		m_TimeSinceSeen += deltaTime;
	}
}

void Enemy::ReportStimulus(const Vector3& position, float strength)
{
	// 音などの刺激。見えたときと同じく「場所の記憶」と「警戒度」に入れるだけで、
	// あとは状態遷移が勝手に反応してくれる。
	m_Suspicion = std::clamp(m_Suspicion + strength, 0.0f, 1.0f);
	m_LastKnownPosition = position;
	m_HasLastKnown = true;
}

bool Enemy::TakeHit(const Vector3& shooterPosition, const Vector3& direction, int damage, bool head)
{
	if (m_State == State::Down)
	{
		return false;
	}
	m_Health = (std::max)(0, m_Health - damage);
	m_HeadHit = head;

	// 撃たれたので、撃った人の場所はわかる(見えたのと同じ扱いにして、追いかけてくる)
	m_LastKnownPosition = shooterPosition;
	m_HasLastKnown = true;
	m_Suspicion = 1.0f;
	m_TimeSinceSeen = 0.0f;

	// 弾の向きへ少し押される(すぐに止まる)
	Vector3 push(direction.x, 0.0f, direction.z);
	if (push.LengthSquared() > 0.0001f)
	{
		push.Normalize();
		// 弾が体の正面と同じ向きへ飛んできた(背中を撃たれた)なら前へ、そうでなければ後ろへ倒れる
		m_TiltSign = push.Dot(GetFacing()) > 0.0f ? -1.0f : 1.0f;
		const float speed = m_Settings.knockbackSpeed * (head ? m_Settings.headStaggerScale : 1.0f);
		m_Velocity.x += push.x * speed;
		m_Velocity.z += push.z * speed;
	}

	if (m_Health <= 0)
	{
		ChangeState(State::Down, head ? u8"頭を撃たれて倒れた" : u8"撃たれて倒れた");
		return true;
	}
	ChangeState(State::Stagger, FormatReason(
		head ? u8"頭を撃たれた(残りの体力 %.0f)" : u8"撃たれた(残りの体力 %.0f)",
		static_cast<float>(m_Health)));
	return false;
}

Capsule Enemy::GetHitCapsule() const
{
	return CollisionWorld::MakeUprightCapsule(m_Transform.position, m_Settings.radius, m_Settings.height);
}

// =============================================================================
// 状態遷移(FSM)
//   状態を切り替えるのは ChangeState だけ。切り替えるたびに理由を記録するので、
//   ImGui で「いつ・なぜ」切り替わったかを後から確認できる。
// =============================================================================

void Enemy::UpdateStateMachine(float deltaTime)
{
	m_StateTime += deltaTime;
	switch (m_State)
	{
	case State::Patrol: UpdatePatrol(deltaTime); break;
	case State::Alert: UpdateAlert(deltaTime); break;
	case State::Investigate: UpdateInvestigate(deltaTime); break;
	case State::Chase: UpdateChase(deltaTime); break;
	case State::Lost: UpdateLost(deltaTime); break;
	case State::Stagger: UpdateStagger(deltaTime); break;
	case State::Down: UpdateDown(deltaTime); break;
	}
}

void Enemy::ChangeState(State next, const std::string& reason)
{
	TransitionRecord record;
	record.time = m_Time;
	record.from = m_State;
	record.to = next;
	record.reason = reason;
	m_TransitionLog.push_front(record);
	if (m_TransitionLog.size() > kMaxTransitionLog)
	{
		m_TransitionLog.pop_back();
	}

	m_State = next;
	m_StateTime = 0.0f;
	EnterState(next);
}

// 状態に入った瞬間に 1 回だけやること
void Enemy::EnterState(State state)
{
	m_LookingAround = false;
	m_HasDesiredYaw = false;
	m_RepathTimer = 0.0f;
	m_TouchingPlayer = false;

	switch (state)
	{
	case State::Patrol:
		// 巡回ルートの続きへ(UpdatePatrol が経路を引く)
		StopMoving();
		m_WaitTimer = 0.0f;
		break;

	case State::Alert:
		// 立ち止まって、気配のした方を向く
		StopMoving();
		FaceTowards(m_LastKnownPosition);
		break;

	case State::Investigate:
		m_InvestigateTarget = m_LastKnownPosition;
		MoveTo(m_InvestigateTarget);
		break;

	case State::Chase:
		m_Suspicion = 1.0f;
		if (m_Player != nullptr)
		{
			MoveTo(m_Player->GetTransform().position);
		}
		break;

	case State::Lost:
		// 最後に見た場所へ向かう
		MoveTo(m_LastKnownPosition);
		break;

	case State::Stagger:
	case State::Down:
		// その場で止まる(押された分だけ少し滑る)。傾きは今の傾きから始める
		StopMoving();
		m_TiltStart = m_Tilt;
		break;
	}
}

void Enemy::ReturnToPatrol(const std::string& reason)
{
	// すぐにまた Alert に戻らないよう、警戒度をしきい値の半分より下に落とす
	m_Suspicion = (std::min)(m_Suspicion, m_Settings.alertThreshold * 0.5f);
	ChangeState(State::Patrol, reason);
}

// ---- Patrol: 巡回ルートの地点を順番に回る ----
void Enemy::UpdatePatrol(float deltaTime)
{
	if (m_Suspicion >= m_Settings.alertThreshold)
	{
		ChangeState(State::Alert, FormatReason(u8"警戒度 %.2f", m_Suspicion));
		return;
	}

	if (m_PatrolRoute.empty())
	{
		return;
	}
	if (m_MoveStatus == MoveStatus::Arrived || m_MoveStatus == MoveStatus::NoPath)
	{
		// 着いたら少し立ち止まってから、次の地点へ
		m_WaitTimer += deltaTime;
		if (m_WaitTimer >= m_Settings.patrolWait)
		{
			m_WaitTimer = 0.0f;
			m_PatrolIndex = (m_PatrolIndex + 1) % m_PatrolRoute.size();
			MoveTo(m_PatrolRoute[m_PatrolIndex]);
		}
	}
	else if (m_MoveStatus == MoveStatus::Idle)
	{
		MoveTo(m_PatrolRoute[m_PatrolIndex]);
	}
}

// ---- Alert: 止まって気配の方を見る。警戒度しだいで調べに行くか、元に戻る ----
void Enemy::UpdateAlert(float /*deltaTime*/)
{
	FaceTowards(m_LastKnownPosition); // 気配が動いたら向きも追う

	if (m_Suspicion >= 1.0f)
	{
		ChangeState(State::Chase, u8"警戒度が最大になった");
	}
	else if (m_Suspicion >= m_Settings.investigateThreshold)
	{
		ChangeState(State::Investigate, FormatReason(u8"警戒度 %.2f", m_Suspicion));
	}
	else if (m_Suspicion <= 0.0f && m_StateTime >= m_Settings.alertMinTime)
	{
		ReturnToPatrol(u8"警戒度が 0 に戻った");
	}
}

// ---- Investigate: 気配のした場所へ行き、見回して、何もなければ巡回に戻る ----
void Enemy::UpdateInvestigate(float deltaTime)
{
	if (m_Suspicion >= 1.0f)
	{
		ChangeState(State::Chase, u8"調べている途中で見つけた");
		return;
	}

	// 調べる場所が大きく変わったら(また気配がしたら)、そちらへ経路を引き直す
	if (!m_LookingAround &&
		HorizontalDistance(m_LastKnownPosition, m_InvestigateTarget) > kRetargetDistance)
	{
		m_InvestigateTarget = m_LastKnownPosition;
		MoveTo(m_InvestigateTarget);
	}

	if (m_MoveStatus == MoveStatus::Arrived || m_MoveStatus == MoveStatus::NoPath)
	{
		if (!m_LookingAround)
		{
			StartLookAround();
		}
		if (UpdateLookAround(deltaTime, m_Settings.lookAroundTime))
		{
			ReturnToPatrol(u8"調べたが何もなかった");
		}
	}
}

// ---- Chase: 見えている間はプレイヤーの今の位置へ、見えなくなったら最後に見た場所へ ----
void Enemy::UpdateChase(float deltaTime)
{
	if (m_Player == nullptr)
	{
		return;
	}

	if (m_TimeSinceSeen >= m_Settings.loseSightTime)
	{
		ChangeState(State::Lost, FormatReason(u8"%.1f 秒見えなかった", m_TimeSinceSeen));
		return;
	}

	// 捕まえた判定(ゲームオーバーは 11/19-25 の作業。今は回数を数えるだけ)
	const Vector3 playerPosition = m_Player->GetTransform().position;
	const bool touching =
		HorizontalDistance(m_Transform.position, playerPosition) <= m_Settings.catchDistance;
	if (touching && !m_TouchingPlayer)
	{
		++m_CatchCount;
	}
	m_TouchingPlayer = touching;
	if (touching)
	{
		StopMoving();
		FaceTowards(playerPosition);
		return;
	}

	// プレイヤーは動き続けるので、一定間隔で経路を引き直す。
	// 見えている間は今の位置、見えていない間は最後に見た場所へ向かう。
	m_RepathTimer -= deltaTime;
	if (m_RepathTimer <= 0.0f || m_MoveStatus != MoveStatus::Moving)
	{
		m_RepathTimer = m_Settings.repathInterval;
		MoveTo(m_Sight.bodySeen ? playerPosition : m_LastKnownPosition);
	}
}

// ---- Lost: 最後に見た場所まで行って探す。見つけたら再び追いかける ----
void Enemy::UpdateLost(float deltaTime)
{
	if (m_Sight.bodySeen)
	{
		ChangeState(State::Chase, u8"見失った後にまた見つけた");
		return;
	}

	if (m_MoveStatus == MoveStatus::Arrived || m_MoveStatus == MoveStatus::NoPath)
	{
		if (!m_LookingAround)
		{
			StartLookAround();
		}
		if (UpdateLookAround(deltaTime, m_Settings.searchTime))
		{
			ReturnToPatrol(u8"探したが見つからなかった");
		}
	}
}

// ---- Stagger: ひるんで止まる。立ち直ったら、撃った相手を追いかける ----
void Enemy::UpdateStagger(float /*deltaTime*/)
{
	if (m_StateTime >= GetStaggerDuration())
	{
		// AI を止めている的は、追いかけずにその場に立つ
		if (m_AIEnabled) { ChangeState(State::Chase, u8"ひるみから立ち直った"); }
		else { ChangeState(State::Patrol, u8"ひるみから立ち直った(AI 停止中)"); }
	}
}

// ---- Down: 倒れている。downTime たったら起き上がり、撃たれた場所を探しに行く ----
void Enemy::UpdateDown(float /*deltaTime*/)
{
	if (m_Settings.downTime <= 0.0f)
	{
		return; // 起き上がらない
	}
	if (m_StateTime >= m_Settings.fallTime + m_Settings.downTime + m_Settings.getUpTime)
	{
		m_Health = m_Settings.maxHealth;
		if (m_AIEnabled) { ChangeState(State::Lost, u8"起き上がった"); }
		else { ChangeState(State::Patrol, u8"起き上がった(AI 停止中)"); }
	}
}

float Enemy::GetStaggerDuration() const
{
	return m_Settings.staggerTime * (m_HeadHit ? m_Settings.headStaggerScale : 1.0f);
}

void Enemy::UpdateTilt()
{
	// 倒れる向きは m_TiltSign(+ = 後ろ、- = 前)
	const float lying = kPi * 0.5f * m_TiltSign;
	const float t = m_StateTime;
	auto smooth = [](float x)
	{
		x = std::clamp(x, 0.0f, 1.0f);
		return x * x * (3.0f - 2.0f * x);
	};

	switch (m_State)
	{
	case State::Stagger:
	{
		// 一瞬で後ろへのけぞり(attack 秒)、ゆっくり戻る
		constexpr float kAttack = 0.08f;
		const float lean = m_Settings.staggerLeanDeg * (kPi / 180.0f) *
			(m_HeadHit ? m_Settings.headStaggerScale : 1.0f) * m_TiltSign;
		const float duration = (std::max)(GetStaggerDuration(), kAttack + 0.01f);
		if (t < kAttack)
		{
			const float u = t / kAttack;
			m_Tilt = m_TiltStart + (lean - m_TiltStart) * (1.0f - (1.0f - u) * (1.0f - u));
		}
		else
		{
			m_Tilt = lean * (1.0f - smooth((t - kAttack) / (duration - kAttack)));
		}
		break;
	}
	case State::Down:
		if (t < m_Settings.fallTime)
		{
			// だんだん速く倒れる(重さで倒れていく感じ)
			const float u = t / (std::max)(m_Settings.fallTime, 0.01f);
			m_Tilt = m_TiltStart + (lying - m_TiltStart) * u * u;
		}
		else if (m_Settings.downTime > 0.0f && t > m_Settings.fallTime + m_Settings.downTime)
		{
			const float u = (t - m_Settings.fallTime - m_Settings.downTime) / (std::max)(m_Settings.getUpTime, 0.01f);
			m_Tilt = lying * (1.0f - smooth(u));
		}
		else
		{
			m_Tilt = lying;
		}
		break;
	default:
	{
		// ほかの状態では立っている(少し残っていても、すぐに戻す)
		const float step = (std::min)(std::fabs(m_Tilt), kDeltaTime * 4.0f);
		m_Tilt -= std::copysign(step, m_Tilt);
		break;
	}
	}
}

void Enemy::PlaceAt(const Vector3& position, float yaw)
{
	m_Transform.position = position;
	m_Transform.rotation = Vector3(0.0f, yaw, 0.0f);
	m_Velocity = Vector3(0.0f, 0.0f, 0.0f);
	m_HasDesiredYaw = false;
	m_LookingAround = false;
	StopMoving();
	// 練習の的: その場に立たせる(AI を止める。敵タブの「AI を動かす」で戻せる)
	if (m_State != State::Down)
	{
		ChangeState(State::Patrol, u8"呼ばれた(撃つ練習の的)");
	}
	SetAIEnabled(false);
}

void Enemy::ForceState(State state, const std::string& reason)
{
	if (state == State::Investigate || state == State::Chase || state == State::Lost)
	{
		// デバッグ用: プレイヤーの今の位置を「最後に感じた場所」にする
		if (m_Player != nullptr)
		{
			m_LastKnownPosition = m_Player->GetTransform().position;
			m_HasLastKnown = true;
		}
		m_Suspicion = (std::max)(m_Suspicion,
			state == State::Investigate ? m_Settings.investigateThreshold : 1.0f);
		if (state == State::Chase)
		{
			m_TimeSinceSeen = 0.0f;
		}
	}
	else if (state == State::Patrol)
	{
		m_Suspicion = 0.0f;
	}
	if (m_Health <= 0)
	{
		m_Health = m_Settings.maxHealth; // 倒れていた敵を動かすときは、体力も戻す
	}
	ChangeState(state, reason);
}

// -----------------------------------------------------------------------------
// 向き(見回し・気配の方を向く)
// -----------------------------------------------------------------------------
void Enemy::FaceTowards(const Vector3& point)
{
	const Vector3 to = point - m_Transform.position;
	if (Vector2(to.x, to.z).LengthSquared() > 0.0001f)
	{
		m_DesiredYaw = std::atan2(to.x, to.z);
		m_HasDesiredYaw = true;
	}
}

void Enemy::StartLookAround()
{
	m_LookingAround = true;
	m_LookTimer = 0.0f;
	m_LookBaseYaw = m_Transform.rotation.y;
}

bool Enemy::UpdateLookAround(float deltaTime, float duration)
{
	// 今向いている方向を中心に、左右へゆっくり首を振る(sin で往復)
	m_LookTimer += deltaTime;
	const float phase = m_LookTimer / (std::max)(duration, 0.1f) * 2.0f * kPi;
	m_DesiredYaw = WrapAngle(m_LookBaseYaw + std::sin(phase) * kLookAroundAngle);
	m_HasDesiredYaw = true;
	return m_LookTimer >= duration;
}

// =============================================================================
// 移動(A* の経路に沿って歩く)
// =============================================================================

bool Enemy::MoveTo(const Vector3& target)
{
	m_Destination = target;
	m_PathIndex = 0;
	m_StuckTimer = 0.0f;
	m_StuckCheckPosition = m_Transform.position;

	if (m_World == nullptr || m_Graph == nullptr ||
		!m_Graph->FindPath(*m_World, GetAgent(), m_Transform.position, target, m_Path))
	{
		m_Path.clear();
		m_MoveStatus = MoveStatus::NoPath;
		return false;
	}

	m_MoveStatus = MoveStatus::Moving;
	return true;
}

void Enemy::StopMoving()
{
	m_Path.clear();
	m_PathIndex = 0;
	m_StuckTimer = 0.0f;
	m_StuckRetries = 0;
	m_MoveStatus = MoveStatus::Idle;
}

float Enemy::GetCurrentMaxSpeed() const
{
	switch (m_State)
	{
	case State::Investigate: return m_Settings.investigateSpeed;
	case State::Chase: return m_Settings.chaseSpeed;
	case State::Lost: return m_Settings.searchSpeed;
	default: return m_Settings.walkSpeed;
	}
}

void Enemy::FollowPath(float deltaTime)
{
	Vector3 wish(0.0f, 0.0f, 0.0f);
	float maxSpeed = GetCurrentMaxSpeed();

	if (m_MoveStatus == MoveStatus::Moving)
	{
		// 通り過ぎた点を飛ばす。最後の点は arriveDistance まで近づく必要があるが、
		// 途中の点は角を曲がれるくらい(半径分)近づけば次へ進む。
		while (m_PathIndex < m_Path.size())
		{
			const bool last = m_PathIndex + 1 == m_Path.size();
			const float reach = last ? m_Settings.arriveDistance : m_Settings.radius;
			if (HorizontalDistance(m_Transform.position, m_Path[m_PathIndex]) > reach)
			{
				break;
			}
			++m_PathIndex;
		}

		if (m_PathIndex >= m_Path.size())
		{
			m_MoveStatus = MoveStatus::Arrived;
		}
		else
		{
			const Vector3 toNext = m_Path[m_PathIndex] - m_Transform.position;
			wish = Vector3(toNext.x, 0.0f, toNext.z);
			wish /= wish.Length();

			// 目的地の手前で減速して、行き過ぎないようにする
			const float remaining = GetRemainingPathLength();
			const float brakingDistance = maxSpeed * 0.5f;
			if (remaining < brakingDistance)
			{
				maxSpeed *= (std::max)(remaining / brakingDistance, 0.2f);
			}
		}
	}

	// 水平の速度は目標の速さへなめらかに近づける。縦は重力で落ちる。
	Vector3 horizontal(m_Velocity.x, 0.0f, m_Velocity.z);
	horizontal = Vector3::Lerp(horizontal, wish * maxSpeed,
		SmoothFactor(m_Settings.acceleration, deltaTime));
	m_Velocity.x = horizontal.x;
	m_Velocity.z = horizontal.z;
	m_Velocity.y = (std::max)(m_Velocity.y - m_Settings.gravity * deltaTime, -kMaxFallSpeed);

	// 壁に沿って滑りながら動く(プレイヤーと同じ当たり判定)
	const Vector3 start = m_Transform.position;
	const CollisionWorld::MoveResult result = m_World->MoveCapsule(
		start, m_Settings.radius, m_Settings.height, m_Velocity * deltaTime);
	m_Transform.position = result.position;

	const Vector3 moved = (result.position - start) / deltaTime;
	m_Velocity.x = moved.x;
	m_Velocity.z = moved.z;
	if (result.grounded && m_Velocity.y < 0.0f)
	{
		m_Velocity.y = 0.0f;
	}

	// 向き: 歩いている間は進む方向、止まっている間は向きたい方向(気配・見回し)
	// (ひるみ中・倒れている間は、押されて動いても向きを変えない)
	float targetYaw = m_Transform.rotation.y;
	bool turn = false;
	if (m_State == State::Stagger || m_State == State::Down)
	{
		turn = false;
	}
	else if (GetHorizontalSpeed() > kMovingSpeed)
	{
		targetYaw = std::atan2(m_Velocity.x, m_Velocity.z);
		turn = true;
	}
	else if (m_HasDesiredYaw)
	{
		targetYaw = m_DesiredYaw;
		turn = true;
	}
	if (turn)
	{
		const float difference = WrapAngle(targetYaw - m_Transform.rotation.y);
		m_Transform.rotation.y = WrapAngle(m_Transform.rotation.y +
			difference * SmoothFactor(m_Settings.turnSpeed, deltaTime));
	}

	UpdateStuckCheck(deltaTime);
}

void Enemy::UpdateStuckCheck(float deltaTime)
{
	if (m_MoveStatus != MoveStatus::Moving)
	{
		m_StuckRetries = 0;
		return;
	}

	m_StuckTimer += deltaTime;
	if (m_StuckTimer < kStuckTime)
	{
		return;
	}

	const float progress = HorizontalDistance(m_Transform.position, m_StuckCheckPosition);
	m_StuckTimer = 0.0f;
	m_StuckCheckPosition = m_Transform.position;
	if (progress >= kStuckDistance)
	{
		m_StuckRetries = 0;
		return;
	}

	// 角に押されて経路から外れた、などで進めないときは、今の場所から探し直す。
	// 何度やってもだめなら、行けない場所としてあきらめる(NoPath)。
	if (++m_StuckRetries > kMaxStuckRetries)
	{
		m_Path.clear();
		m_MoveStatus = MoveStatus::NoPath;
		return;
	}
	const int retries = m_StuckRetries;
	MoveTo(m_Destination);
	m_StuckRetries = retries;
}

float Enemy::GetRemainingPathLength() const
{
	if (m_PathIndex >= m_Path.size())
	{
		return 0.0f;
	}
	float length = HorizontalDistance(m_Transform.position, m_Path[m_PathIndex]);
	for (std::size_t i = m_PathIndex + 1; i < m_Path.size(); ++i)
	{
		length += HorizontalDistance(m_Path[i - 1], m_Path[i]);
	}
	return length;
}

// =============================================================================
// 取得・表示
// =============================================================================

float Enemy::GetHorizontalSpeed() const
{
	return Vector2(m_Velocity.x, m_Velocity.z).Length();
}

Vector3 Enemy::GetEyePosition() const
{
	return m_Transform.position + Vector3(0.0f, m_Settings.height - 0.15f, 0.0f);
}

Vector3 Enemy::GetFacing() const
{
	const float yaw = m_Transform.rotation.y;
	return Vector3(std::sin(yaw), 0.0f, std::cos(yaw));
}

const char* Enemy::GetStateName(State state)
{
	switch (state)
	{
	case State::Patrol: return "Patrol";
	case State::Alert: return "Alert";
	case State::Investigate: return "Investigate";
	case State::Chase: return "Chase";
	case State::Lost: return "Lost";
	case State::Stagger: return "Stagger";
	case State::Down: return "Down";
	}
	return "Unknown";
}

const char* Enemy::GetMoveStatusName(MoveStatus status)
{
	switch (status)
	{
	case MoveStatus::Idle: return "Idle";
	case MoveStatus::Moving: return "Moving";
	case MoveStatus::Arrived: return "Arrived";
	case MoveStatus::NoPath: return "NoPath";
	}
	return "Unknown";
}

void Enemy::AddDebugShapes(DebugDraw& debugDraw, bool showPath, bool showVision) const
{
	const Color stateColor = GetStateColor(m_State);
	const Color dimColor(stateColor.x * 0.4f, stateColor.y * 0.4f, stateColor.z * 0.4f, 1.0f);
	const Vector3 eye = GetEyePosition();
	const Vector3 facing = GetFacing();

	// 体(状態の色。弾の当たり判定と同じ形)と、向いている方向。倒れている間は弾が当たらないので描かない
	if (IsShootable())
	{
		const Capsule capsule = GetHitCapsule();
		debugDraw.AddCapsule(capsule.start, capsule.end, capsule.radius, stateColor);
	}
	const Vector3 chest = m_Transform.position + Vector3(0.0f, m_Settings.height * 0.6f, 0.0f);
	debugDraw.AddLine(chest, chest + facing * (m_Settings.radius + 0.6f), stateColor);

	// 警戒度のバー(頭の上。塗られた部分 = 警戒度)
	{
		const Vector3 barCenter = m_Transform.position + Vector3(0.0f, m_Settings.height + 0.35f, 0.0f);
		const Vector3 left = barCenter - Vector3(0.5f, 0.0f, 0.0f);
		const Vector3 right = barCenter + Vector3(0.5f, 0.0f, 0.0f);
		const Vector3 fill = Vector3::Lerp(left, right, m_Suspicion);
		const Vector3 up(0.0f, 0.04f, 0.0f);
		debugDraw.AddLine(left, right, Color(0.35f, 0.35f, 0.35f, 1.0f));
		if (m_Suspicion > 0.0f)
		{
			debugDraw.AddLine(left + up, fill + up, stateColor);
			debugDraw.AddLine(left - up, fill - up, stateColor);
		}
		// しきい値の目盛り(Alert / Investigate)
		for (float threshold : { m_Settings.alertThreshold, m_Settings.investigateThreshold })
		{
			const Vector3 mark = Vector3::Lerp(left, right, threshold);
			debugDraw.AddLine(mark - up * 2.0f, mark + up * 2.0f, Color(0.8f, 0.8f, 0.8f, 1.0f));
		}
	}

	if (showVision)
	{
		const float halfAngle = m_PerceptionSettings.viewHalfAngleDeg * kPi / 180.0f;
		const float tanHalf = std::tan((std::min)(halfAngle, 1.5f));

		// 視界コーン: 暗い色 = 明るいときの最大距離、明るい色 = 今の明るさで実際に見える距離
		const float maxDistance = m_PerceptionSettings.viewDistance;
		debugDraw.AddCone(eye, facing, maxDistance, tanHalf * maxDistance, dimColor);
		if (m_Sight.effectiveViewDistance > 0.0f)
		{
			const float effective = m_Sight.effectiveViewDistance;
			debugDraw.AddCone(eye, facing, effective, tanHalf * effective, stateColor);
		}

		// 気配で気づく範囲(床の円)
		const int segments = 24;
		const float nearRadius = m_PerceptionSettings.nearSenseDistance;
		const Vector3 floor = m_Transform.position + Vector3(0.0f, 0.05f, 0.0f);
		for (int i = 0; i < segments; ++i)
		{
			const float a0 = 2.0f * kPi * i / segments;
			const float a1 = 2.0f * kPi * (i + 1) / segments;
			debugDraw.AddLine(
				floor + Vector3(std::sin(a0), 0.0f, std::cos(a0)) * nearRadius,
				floor + Vector3(std::sin(a1), 0.0f, std::cos(a1)) * nearRadius,
				dimColor);
		}

		// 体の 3 点へのレイ(緑 = 通る、赤 = さえぎられている)。範囲内にいるときだけ。
		if (m_AIEnabled && m_Player != nullptr &&
			(m_Sight.inNearSense || m_Sight.distance <= maxDistance))
		{
			for (int i = 0; i < EnemyPerception::kBodyPointCount; ++i)
			{
				debugDraw.AddLine(eye, m_Sight.bodyPoints[i], m_Sight.bodyPointVisible[i]
					? Color(0.2f, 1.0f, 0.3f, 1.0f)
					: Color(0.8f, 0.15f, 0.15f, 1.0f));
			}
		}

		// 最後に何かを感じた場所(紫の印)
		if (m_HasLastKnown)
		{
			const Color markColor(0.75f, 0.35f, 1.0f, 1.0f);
			const Vector3 mark = m_LastKnownPosition + Vector3(0.0f, 0.05f, 0.0f);
			debugDraw.AddLine(mark + Vector3(-0.3f, 0.0f, -0.3f), mark + Vector3(0.3f, 0.0f, 0.3f), markColor);
			debugDraw.AddLine(mark + Vector3(-0.3f, 0.0f, 0.3f), mark + Vector3(0.3f, 0.0f, -0.3f), markColor);
			debugDraw.AddLine(mark, mark + Vector3(0.0f, 1.0f, 0.0f), markColor);
		}
	}

	if (!showPath || m_PathIndex >= m_Path.size())
	{
		return;
	}

	// これから歩く経路(黄色)。床から少し浮かせて描く。
	const Color pathColor(1.0f, 0.95f, 0.3f, 1.0f);
	const Vector3 lift(0.0f, 0.1f, 0.0f);
	Vector3 previous = m_Transform.position;
	for (std::size_t i = m_PathIndex; i < m_Path.size(); ++i)
	{
		debugDraw.AddLine(previous + lift, m_Path[i] + lift, pathColor);
		previous = m_Path[i];
	}
	debugDraw.AddSphere(m_Path.back() + lift, 0.25f, pathColor, 12, 4);
}
