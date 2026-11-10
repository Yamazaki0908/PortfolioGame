#include "Collision.h"

#include <algorithm>
#include <cfloat>
#include <cmath>

using DirectX::SimpleMath::Vector3;

namespace
{
	constexpr float kEpsilon = 0.000001f;

	// Extra distance added when pushing out, so the next test starts just
	// outside the surface instead of exactly on it.
	constexpr float kSkinWidth = 0.0001f;

	// Contacts whose normal points this much up count as standing on ground.
	constexpr float kGroundNormalY = 0.7f;

	constexpr int kMaxResolveIterations = 4;
	constexpr int kMaxMoveSteps = 64;

	float GetAxis(const Vector3& v, int axis)
	{
		return axis == 0 ? v.x : (axis == 1 ? v.y : v.z);
	}

	Vector3 AxisVector(int axis, float sign)
	{
		Vector3 v(0.0f, 0.0f, 0.0f);
		if (axis == 0) { v.x = sign; }
		else if (axis == 1) { v.y = sign; }
		else { v.z = sign; }
		return v;
	}
}

namespace Collision
{
	Vector3 ClosestPointOnSegment(
		const Vector3& start, const Vector3& end, const Vector3& point)
	{
		const Vector3 segment = end - start;
		const float lengthSquared = segment.LengthSquared();
		if (lengthSquared < kEpsilon)
		{
			return start;
		}

		const float t = std::clamp(
			(point - start).Dot(segment) / lengthSquared, 0.0f, 1.0f);
		return start + segment * t;
	}

	Vector3 ClosestPointOnAABB(const AABB& box, const Vector3& point)
	{
		return Vector3(
			std::clamp(point.x, box.min.x, box.max.x),
			std::clamp(point.y, box.min.y, box.max.y),
			std::clamp(point.z, box.min.z, box.max.z));
	}

	bool CapsuleVsAABB(
		const Capsule& capsule, const AABB& box, CollisionContact* contact)
	{
		// Find the closest pair of points between the segment and the box by
		// projecting back and forth. Both shapes are convex, so this converges
		// quickly; a few rounds are enough for character-sized capsules.
		Vector3 onSegment = ClosestPointOnSegment(
			capsule.start, capsule.end, box.GetCenter());
		Vector3 onBox = ClosestPointOnAABB(box, onSegment);
		for (int i = 0; i < 4; ++i)
		{
			onSegment = ClosestPointOnSegment(
				capsule.start, capsule.end, onBox);
			onBox = ClosestPointOnAABB(box, onSegment);
		}

		const Vector3 separation = onSegment - onBox;
		const float distanceSquared = separation.LengthSquared();
		const float radius = capsule.radius;
		if (distanceSquared >= radius * radius)
		{
			return false;
		}

		if (contact == nullptr)
		{
			return true;
		}

		if (distanceSquared > kEpsilon * kEpsilon)
		{
			const float distance = std::sqrt(distanceSquared);
			contact->normal = separation / distance;
			contact->depth = radius - distance;
			return true;
		}

		// The segment itself is inside the box. Push out along the box axis
		// that needs the shortest move.
		float bestDepth = FLT_MAX;
		for (int axis = 0; axis < 3; ++axis)
		{
			const float capsuleMin =
				(std::min)(GetAxis(capsule.start, axis), GetAxis(capsule.end, axis)) - radius;
			const float capsuleMax =
				(std::max)(GetAxis(capsule.start, axis), GetAxis(capsule.end, axis)) + radius;

			const float pushPositive = GetAxis(box.max, axis) - capsuleMin;
			if (pushPositive < bestDepth)
			{
				bestDepth = pushPositive;
				contact->normal = AxisVector(axis, 1.0f);
			}

			const float pushNegative = capsuleMax - GetAxis(box.min, axis);
			if (pushNegative < bestDepth)
			{
				bestDepth = pushNegative;
				contact->normal = AxisVector(axis, -1.0f);
			}
		}
		contact->depth = bestDepth;
		return true;
	}

	bool RayVsAABB(
		const Vector3& origin,
		const Vector3& direction,
		float maxDistance,
		const AABB& box,
		float& outDistance,
		Vector3& outNormal)
	{
		// Slab test: intersect the ray with the three pairs of parallel planes.
		float tEnter = 0.0f;
		float tExit = maxDistance;
		bool entered = false;
		Vector3 enterNormal(0.0f, 0.0f, 0.0f);

		for (int axis = 0; axis < 3; ++axis)
		{
			const float o = GetAxis(origin, axis);
			const float d = GetAxis(direction, axis);
			const float boxMin = GetAxis(box.min, axis);
			const float boxMax = GetAxis(box.max, axis);

			if (std::fabs(d) < kEpsilon)
			{
				if (o < boxMin || o > boxMax)
				{
					return false;
				}
				continue;
			}

			float tNear = (boxMin - o) / d;
			float tFar = (boxMax - o) / d;
			// Moving in +axis enters through the min face, whose normal is -axis.
			Vector3 nearNormal = AxisVector(axis, -1.0f);
			if (tNear > tFar)
			{
				std::swap(tNear, tFar);
				nearNormal = AxisVector(axis, 1.0f);
			}

			if (tNear > tEnter)
			{
				tEnter = tNear;
				enterNormal = nearNormal;
				entered = true;
			}
			tExit = (std::min)(tExit, tFar);
			if (tEnter > tExit)
			{
				return false;
			}
		}

		if (!entered)
		{
			return false;
		}

		outDistance = tEnter;
		outNormal = enterNormal;
		return true;
	}
}

int CollisionWorld::AddBox(const AABB& box)
{
	AABB sorted;
	sorted.min = Vector3::Min(box.min, box.max);
	sorted.max = Vector3::Max(box.min, box.max);
	m_Boxes.push_back(sorted);
	return static_cast<int>(m_Boxes.size()) - 1;
}

void CollisionWorld::Clear()
{
	m_Boxes.clear();
}

bool CollisionWorld::Raycast(
	const Vector3& origin,
	const Vector3& direction,
	float maxDistance,
	RaycastHit* hit) const
{
	Vector3 dir = direction;
	if (dir.LengthSquared() < kEpsilon || maxDistance <= 0.0f)
	{
		return false;
	}
	dir.Normalize();

	bool found = false;
	float nearest = maxDistance;
	for (std::size_t i = 0; i < m_Boxes.size(); ++i)
	{
		float distance = 0.0f;
		Vector3 normal;
		if (Collision::RayVsAABB(origin, dir, nearest, m_Boxes[i], distance, normal) &&
			distance <= nearest)
		{
			nearest = distance;
			found = true;
			if (hit != nullptr)
			{
				hit->distance = distance;
				hit->point = origin + dir * distance;
				hit->normal = normal;
				hit->boxIndex = static_cast<int>(i);
			}
		}
	}
	return found;
}

bool CollisionWorld::OverlapCapsule(const Capsule& capsule) const
{
	for (const AABB& box : m_Boxes)
	{
		if (Collision::CapsuleVsAABB(capsule, box, nullptr))
		{
			return true;
		}
	}
	return false;
}

Capsule CollisionWorld::MakeUprightCapsule(
	const Vector3& feetPosition, float radius, float height)
{
	Capsule capsule;
	capsule.radius = radius;
	capsule.start = feetPosition + Vector3(0.0f, radius, 0.0f);
	capsule.end = feetPosition +
		Vector3(0.0f, (std::max)(height - radius, radius), 0.0f);
	return capsule;
}

CollisionWorld::MoveResult CollisionWorld::MoveCapsule(
	const Vector3& feetPosition,
	float radius,
	float height,
	const Vector3& delta) const
{
	MoveResult result;
	result.position = feetPosition;

	// Split long moves so one step never jumps past a thin wall.
	const float maxStep = (std::max)(radius * 0.5f, 0.01f);
	const int steps = std::clamp(
		static_cast<int>(std::ceil(delta.Length() / maxStep)), 1, kMaxMoveSteps);
	const Vector3 step = delta / static_cast<float>(steps);

	for (int i = 0; i < steps; ++i)
	{
		result.position += step;
		ResolvePenetration(result, radius, height);
	}
	return result;
}

void CollisionWorld::ResolvePenetration(
	MoveResult& result, float radius, float height) const
{
	for (int iteration = 0; iteration < kMaxResolveIterations; ++iteration)
	{
		bool pushed = false;
		for (const AABB& box : m_Boxes)
		{
			const Capsule capsule =
				MakeUprightCapsule(result.position, radius, height);
			CollisionContact contact;
			if (!Collision::CapsuleVsAABB(capsule, box, &contact))
			{
				continue;
			}

			// Pushing out along the contact normal removes only the part of the
			// move that goes into the surface, which makes the capsule slide.
			result.position += contact.normal * (contact.depth + kSkinWidth);
			pushed = true;

			if (contact.normal.y > kGroundNormalY)
			{
				result.grounded = true;
			}
			else if (contact.normal.y < -kGroundNormalY)
			{
				result.hitCeiling = true;
			}
			else
			{
				result.hitWall = true;
			}
		}

		if (!pushed)
		{
			break;
		}
	}
}
