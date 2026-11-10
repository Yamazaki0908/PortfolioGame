#include "Enemy.h"

#include <algorithm>
#include <cmath>

#include "DebugDraw.h"
#include "Player.h"

using DirectX::SimpleMath::Color;
using DirectX::SimpleMath::Vector2;
using DirectX::SimpleMath::Vector3;

namespace
{
	// Application runs Update at a fixed 60 Hz.
	constexpr float kDeltaTime = 1.0f / 60.0f;

	constexpr float kPi = 3.14159265359f;
	constexpr float kMovingSpeed = 0.1f;
	constexpr float kMaxFallSpeed = 30.0f;
	constexpr float kRespawnHeight = -20.0f;
	constexpr float kStuckTime = 1.0f;      // seconds of no progress before repathing
	constexpr float kStuckDistance = 0.15f; // progress needed within that time
	constexpr int kMaxStuckRetries = 2;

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

	float HorizontalDistance(const Vector3& a, const Vector3& b)
	{
		return Vector2(b.x - a.x, b.z - a.z).Length();
	}
}

Enemy::Enemy(const CollisionWorld* world, const WaypointGraph* graph,
	const Vector3& spawnPosition)
	: m_World(world), m_Graph(graph), m_SpawnPosition(spawnPosition)
{
}

void Enemy::Init()
{
	Respawn();
}

void Enemy::Respawn()
{
	m_Transform.position = m_SpawnPosition;
	m_Transform.rotation = Vector3(0.0f, 0.0f, 0.0f);
	m_Velocity = Vector3(0.0f, 0.0f, 0.0f);
	m_PatrolIndex = 0;
	m_WaitTimer = 0.0f;
	m_RepathTimer = 0.0f;
	StopMoving();
}

void Enemy::SetPatrolRoute(const std::vector<Vector3>& points)
{
	m_PatrolRoute = points;
	m_PatrolIndex = 0;
}

void Enemy::SetOrder(Order order)
{
	m_Order = order;
	m_WaitTimer = 0.0f;
	m_RepathTimer = 0.0f;
	StopMoving();

	if (order == Order::WalkToPlayer && m_Player != nullptr)
	{
		// One trip to where the player stands right now.
		MoveTo(m_Player->GetTransform().position);
	}
}

WaypointGraph::Agent Enemy::GetAgent() const
{
	WaypointGraph::Agent agent;
	agent.radius = m_Settings.radius;
	agent.height = m_Settings.height;
	return agent;
}

bool Enemy::MoveTo(const Vector3& target)
{
	m_Destination = target;
	m_PathIndex = 0;
	m_StuckTimer = 0.0f;
	m_StuckCheckPosition = m_Transform.position;
	++m_RepathCount;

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

void Enemy::Update()
{
	if (m_World == nullptr)
	{
		return;
	}

	UpdateOrder(kDeltaTime);
	FollowPath(kDeltaTime);

	if (m_Transform.position.y < kRespawnHeight)
	{
		Respawn();
	}
}

void Enemy::UpdateOrder(float deltaTime)
{
	switch (m_Order)
	{
	case Order::Stop:
		break;

	case Order::Patrol:
		if (m_PatrolRoute.empty())
		{
			break;
		}
		if (m_MoveStatus == MoveStatus::Arrived || m_MoveStatus == MoveStatus::NoPath)
		{
			// Stand for a moment, then head to the next point on the loop.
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
		break;

	case Order::WalkToPlayer:
		break; // the path was set when the order was given

	case Order::FollowPlayer:
		if (m_Player != nullptr)
		{
			// The player keeps moving, so the path is refreshed a few times a second.
			m_RepathTimer -= deltaTime;
			if (m_RepathTimer <= 0.0f)
			{
				m_RepathTimer = m_Settings.repathInterval;
				MoveTo(m_Player->GetTransform().position);
			}
		}
		break;
	}
}

float Enemy::GetCurrentMaxSpeed() const
{
	return m_Order == Order::FollowPlayer ? m_Settings.chaseSpeed : m_Settings.walkSpeed;
}

void Enemy::FollowPath(float deltaTime)
{
	Vector3 wish(0.0f, 0.0f, 0.0f);
	float maxSpeed = GetCurrentMaxSpeed();

	if (m_MoveStatus == MoveStatus::Moving)
	{
		// Skip points already reached. The last one must be reached exactly
		// within arriveDistance; earlier ones only need to be close enough to
		// turn the corner.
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
			const float distance = wish.Length();
			wish /= distance;

			// Slow down near the end so it does not overshoot the destination.
			const float remaining = GetRemainingPathLength();
			const float brakingDistance = maxSpeed * 0.5f;
			if (remaining < brakingDistance)
			{
				maxSpeed *= (std::max)(remaining / brakingDistance, 0.2f);
			}
		}
	}

	Vector3 horizontal(m_Velocity.x, 0.0f, m_Velocity.z);
	horizontal = Vector3::Lerp(horizontal, wish * maxSpeed,
		SmoothFactor(m_Settings.acceleration, deltaTime));
	m_Velocity.x = horizontal.x;
	m_Velocity.z = horizontal.z;
	m_Velocity.y = (std::max)(m_Velocity.y - m_Settings.gravity * deltaTime, -kMaxFallSpeed);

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

	if (GetHorizontalSpeed() > kMovingSpeed)
	{
		const float targetYaw = std::atan2(m_Velocity.x, m_Velocity.z);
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

	// Pushed off the path (for example sliding along a corner): search again
	// from here, and give up after a few tries.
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

const char* Enemy::GetOrderName(Order order)
{
	switch (order)
	{
	case Order::Stop: return "Stop";
	case Order::Patrol: return "Patrol";
	case Order::WalkToPlayer: return "WalkToPlayer";
	case Order::FollowPlayer: return "FollowPlayer";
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

void Enemy::AddDebugShapes(DebugDraw& debugDraw, bool showPath) const
{
	Color color(0.85f, 0.2f, 0.85f, 1.0f);
	if (m_MoveStatus == MoveStatus::NoPath)
	{
		color = Color(1.0f, 0.2f, 0.2f, 1.0f);
	}
	else if (m_Order == Order::FollowPlayer)
	{
		color = Color(1.0f, 0.45f, 0.1f, 1.0f);
	}

	const Capsule capsule = CollisionWorld::MakeUprightCapsule(
		m_Transform.position, m_Settings.radius, m_Settings.height);
	debugDraw.AddCapsule(capsule.start, capsule.end, capsule.radius, color);

	const Vector3 chest = m_Transform.position + Vector3(0.0f, m_Settings.height * 0.6f, 0.0f);
	debugDraw.AddLine(chest, chest + GetFacing() * (m_Settings.radius + 0.6f), color);

	if (!showPath || m_PathIndex >= m_Path.size())
	{
		return;
	}

	// Remaining path, drawn just above the floor.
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
