#pragma once

#include <SimpleMath.h>
#include <vector>

// Axis-aligned box in world space.
struct AABB
{
	DirectX::SimpleMath::Vector3 min{ 0.0f, 0.0f, 0.0f };
	DirectX::SimpleMath::Vector3 max{ 0.0f, 0.0f, 0.0f };

	DirectX::SimpleMath::Vector3 GetCenter() const { return (min + max) * 0.5f; }
	DirectX::SimpleMath::Vector3 GetExtents() const { return (max - min) * 0.5f; }
};

// Capsule = segment between two sphere centers, inflated by radius.
struct Capsule
{
	DirectX::SimpleMath::Vector3 start{ 0.0f, 0.0f, 0.0f };
	DirectX::SimpleMath::Vector3 end{ 0.0f, 0.0f, 0.0f };
	float radius = 0.5f;
};

// How to push a capsule out of a box: move by normal * depth.
struct CollisionContact
{
	DirectX::SimpleMath::Vector3 normal{ 0.0f, 1.0f, 0.0f };
	float depth = 0.0f;
};

struct RaycastHit
{
	float distance = 0.0f;
	DirectX::SimpleMath::Vector3 point{ 0.0f, 0.0f, 0.0f };
	DirectX::SimpleMath::Vector3 normal{ 0.0f, 0.0f, 0.0f };
	int boxIndex = -1;
};

namespace Collision
{
	DirectX::SimpleMath::Vector3 ClosestPointOnSegment(
		const DirectX::SimpleMath::Vector3& start,
		const DirectX::SimpleMath::Vector3& end,
		const DirectX::SimpleMath::Vector3& point);

	DirectX::SimpleMath::Vector3 ClosestPointOnAABB(
		const AABB& box,
		const DirectX::SimpleMath::Vector3& point);

	// Returns true when the capsule overlaps the box. contact may be null.
	bool CapsuleVsAABB(const Capsule& capsule, const AABB& box,
		CollisionContact* contact);

	// direction must be normalized. Rays that start inside the box are ignored.
	bool RayVsAABB(
		const DirectX::SimpleMath::Vector3& origin,
		const DirectX::SimpleMath::Vector3& direction,
		float maxDistance,
		const AABB& box,
		float& outDistance,
		DirectX::SimpleMath::Vector3& outNormal);
}

// Static level geometry that characters collide with and rays test against.
class CollisionWorld
{
public:
	struct MoveResult
	{
		DirectX::SimpleMath::Vector3 position{ 0.0f, 0.0f, 0.0f };
		bool grounded = false;
		bool hitWall = false;
		bool hitCeiling = false;
	};

	int AddBox(const AABB& box);
	void Clear();
	const std::vector<AABB>& GetBoxes() const { return m_Boxes; }

	bool Raycast(
		const DirectX::SimpleMath::Vector3& origin,
		const DirectX::SimpleMath::Vector3& direction,
		float maxDistance,
		RaycastHit* hit) const;

	bool OverlapCapsule(const Capsule& capsule) const;

	// Moves an upright capsule whose bottom touches feetPosition by delta,
	// sliding along anything it touches instead of passing through it.
	MoveResult MoveCapsule(
		const DirectX::SimpleMath::Vector3& feetPosition,
		float radius,
		float height,
		const DirectX::SimpleMath::Vector3& delta) const;

	static Capsule MakeUprightCapsule(
		const DirectX::SimpleMath::Vector3& feetPosition,
		float radius,
		float height);

private:
	void ResolvePenetration(MoveResult& result, float radius, float height) const;

	std::vector<AABB> m_Boxes;
};
