#pragma once

#include <SimpleMath.h>
#include <vector>

#include "Collision.h"
#include "GameObject.h"
#include "WaypointGraph.h"

class DebugDraw;
class Player;

// Enemy that walks to a point along an A* path over the WaypointGraph.
// Transform.position is the feet position.
//
// Orders are a stand-in until the perception FSM decides where to go:
// patrol a loop of points, walk to where the player is, or keep following.
class Enemy : public GameObject
{
public:
	struct Settings
	{
		float walkSpeed = 2.0f;     // units per second
		float chaseSpeed = 3.5f;    // used while following the player
		float acceleration = 10.0f; // higher reaches the target speed sooner
		float turnSpeed = 8.0f;
		float gravity = 20.0f;
		float radius = 0.4f;
		float height = 1.8f;
		float arriveDistance = 0.3f;
		float repathInterval = 0.5f; // seconds between paths while following
		float patrolWait = 1.5f;     // seconds to stand at each patrol point
	};

	enum class Order
	{
		Stop,
		Patrol,
		WalkToPlayer,
		FollowPlayer,
	};

	enum class MoveStatus
	{
		Idle,
		Moving,
		Arrived,
		NoPath,
	};

	Enemy(const CollisionWorld* world, const WaypointGraph* graph,
		const DirectX::SimpleMath::Vector3& spawnPosition);

	void Init() override;
	void Update() override;

	void SetPlayer(const Player* player) { m_Player = player; }
	void SetPatrolRoute(const std::vector<DirectX::SimpleMath::Vector3>& points);
	void SetOrder(Order order);
	void Respawn();

	// Finds a path and starts walking. Returns false when there is no way there.
	bool MoveTo(const DirectX::SimpleMath::Vector3& target);
	void StopMoving();

	Settings& GetSettings() { return m_Settings; }
	const Settings& GetSettings() const { return m_Settings; }
	WaypointGraph::Agent GetAgent() const;

	Order GetOrder() const { return m_Order; }
	MoveStatus GetMoveStatus() const { return m_MoveStatus; }
	static const char* GetOrderName(Order order);
	static const char* GetMoveStatusName(MoveStatus status);

	const std::vector<DirectX::SimpleMath::Vector3>& GetPath() const { return m_Path; }
	std::size_t GetPathIndex() const { return m_PathIndex; }
	float GetRemainingPathLength() const;
	float GetHorizontalSpeed() const;
	DirectX::SimpleMath::Vector3 GetEyePosition() const;
	DirectX::SimpleMath::Vector3 GetFacing() const;
	int GetRepathCount() const { return m_RepathCount; }

	void AddDebugShapes(DebugDraw& debugDraw, bool showPath) const;

private:
	void UpdateOrder(float deltaTime);
	void FollowPath(float deltaTime);
	void UpdateStuckCheck(float deltaTime);
	float GetCurrentMaxSpeed() const;

	const CollisionWorld* m_World = nullptr;
	const WaypointGraph* m_Graph = nullptr;
	const Player* m_Player = nullptr;
	Settings m_Settings;
	DirectX::SimpleMath::Vector3 m_SpawnPosition;
	DirectX::SimpleMath::Vector3 m_Velocity{ 0.0f, 0.0f, 0.0f };

	Order m_Order = Order::Patrol;
	MoveStatus m_MoveStatus = MoveStatus::Idle;
	std::vector<DirectX::SimpleMath::Vector3> m_Path;
	std::size_t m_PathIndex = 0;
	DirectX::SimpleMath::Vector3 m_Destination{ 0.0f, 0.0f, 0.0f };

	std::vector<DirectX::SimpleMath::Vector3> m_PatrolRoute;
	std::size_t m_PatrolIndex = 0;
	float m_WaitTimer = 0.0f;
	float m_RepathTimer = 0.0f;
	int m_RepathCount = 0;

	// Stuck detection: if the enemy barely moves while it should be walking,
	// the path is searched again from where it stands.
	DirectX::SimpleMath::Vector3 m_StuckCheckPosition{ 0.0f, 0.0f, 0.0f };
	float m_StuckTimer = 0.0f;
	int m_StuckRetries = 0;
};
