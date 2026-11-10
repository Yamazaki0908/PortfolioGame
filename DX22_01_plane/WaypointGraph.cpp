#include "WaypointGraph.h"

#include <algorithm>
#include <cfloat>
#include <cmath>
#include <functional>
#include <queue>
#include <utility>

#include "Collision.h"
#include "DebugDraw.h"

using DirectX::SimpleMath::Color;
using DirectX::SimpleMath::Vector3;

namespace
{
	// Capsules are tested slightly above the floor so standing on it does not
	// count as touching it.
	constexpr float kFloorClearance = 0.05f;

	float HorizontalDistance(const Vector3& a, const Vector3& b)
	{
		const float dx = b.x - a.x;
		const float dz = b.z - a.z;
		return std::sqrt(dx * dx + dz * dz);
	}
}

int WaypointGraph::AddNode(const Vector3& position)
{
	Node node;
	node.position = position;
	m_Nodes.push_back(node);
	return static_cast<int>(m_Nodes.size()) - 1;
}

void WaypointGraph::Clear()
{
	m_Nodes.clear();
	m_LastExpanded = 0;
}

bool WaypointGraph::IsWalkable(const CollisionWorld& world, const Agent& agent,
	const Vector3& from, const Vector3& to)
{
	const Vector3 lift(0.0f, kFloorClearance, 0.0f);
	const float distance = HorizontalDistance(from, to);
	// Half-radius steps leave no gap a thin wall could hide in.
	const float step = (std::max)(agent.radius * 0.5f, 0.05f);
	const int samples = (std::max)(1, static_cast<int>(std::ceil(distance / step)));

	for (int i = 0; i <= samples; ++i)
	{
		const float t = static_cast<float>(i) / static_cast<float>(samples);
		const Vector3 point = Vector3::Lerp(from, to, t) + lift;
		if (world.OverlapCapsule(
			CollisionWorld::MakeUprightCapsule(point, agent.radius, agent.height)))
		{
			return false;
		}
	}
	return true;
}

void WaypointGraph::Build(const CollisionWorld& world, const Agent& agent,
	float maxLinkDistance)
{
	for (Node& node : m_Nodes)
	{
		node.links.clear();
		node.blocked = !IsWalkable(world, agent, node.position, node.position);
	}

	const int count = static_cast<int>(m_Nodes.size());
	for (int a = 0; a < count; ++a)
	{
		if (m_Nodes[a].blocked)
		{
			continue;
		}
		for (int b = a + 1; b < count; ++b)
		{
			if (m_Nodes[b].blocked)
			{
				continue;
			}
			const Vector3& pa = m_Nodes[a].position;
			const Vector3& pb = m_Nodes[b].position;
			if (HorizontalDistance(pa, pb) > maxLinkDistance)
			{
				continue;
			}
			if (IsWalkable(world, agent, pa, pb))
			{
				m_Nodes[a].links.push_back(b);
				m_Nodes[b].links.push_back(a);
			}
		}
	}
}

int WaypointGraph::FindNearestReachable(const CollisionWorld& world,
	const Agent& agent, const Vector3& position) const
{
	// Try nodes from nearest to farthest and take the first one in reach.
	std::vector<std::pair<float, int>> candidates;
	for (int i = 0; i < static_cast<int>(m_Nodes.size()); ++i)
	{
		if (!m_Nodes[i].blocked)
		{
			candidates.emplace_back(HorizontalDistance(position, m_Nodes[i].position), i);
		}
	}
	std::sort(candidates.begin(), candidates.end());

	for (const auto& candidate : candidates)
	{
		if (IsWalkable(world, agent, position, m_Nodes[candidate.second].position))
		{
			return candidate.second;
		}
	}
	return -1;
}

bool WaypointGraph::FindPath(int start, int goal, std::vector<int>& outPath) const
{
	outPath.clear();
	m_LastExpanded = 0;

	const int count = static_cast<int>(m_Nodes.size());
	if (start < 0 || start >= count || goal < 0 || goal >= count ||
		m_Nodes[start].blocked || m_Nodes[goal].blocked)
	{
		return false;
	}

	std::vector<float> cost(count, FLT_MAX); // best known distance from start
	std::vector<int> parent(count, -1);
	std::vector<bool> closed(count, false);

	// Open list ordered by cost + straight-line distance to the goal. The
	// straight line never overestimates, so the first time the goal is taken
	// from the list its path is the shortest one.
	using Entry = std::pair<float, int>;
	std::priority_queue<Entry, std::vector<Entry>, std::greater<Entry>> open;

	const Vector3& goalPosition = m_Nodes[goal].position;
	cost[start] = 0.0f;
	open.emplace(Vector3::Distance(m_Nodes[start].position, goalPosition), start);

	while (!open.empty())
	{
		const int current = open.top().second;
		open.pop();
		if (closed[current])
		{
			continue; // stale entry left behind by a cheaper route
		}
		closed[current] = true;
		++m_LastExpanded;

		if (current == goal)
		{
			for (int node = goal; node != -1; node = parent[node])
			{
				outPath.push_back(node);
			}
			std::reverse(outPath.begin(), outPath.end());
			return true;
		}

		for (int next : m_Nodes[current].links)
		{
			if (closed[next])
			{
				continue;
			}
			const float newCost = cost[current] +
				Vector3::Distance(m_Nodes[current].position, m_Nodes[next].position);
			if (newCost < cost[next])
			{
				cost[next] = newCost;
				parent[next] = current;
				open.emplace(newCost +
					Vector3::Distance(m_Nodes[next].position, goalPosition), next);
			}
		}
	}
	return false;
}

bool WaypointGraph::FindPath(const CollisionWorld& world, const Agent& agent,
	const Vector3& from, const Vector3& to, std::vector<Vector3>& outPoints) const
{
	outPoints.clear();

	// Nothing in the way: walk straight there.
	if (IsWalkable(world, agent, from, to))
	{
		outPoints.push_back(to);
		return true;
	}

	const int start = FindNearestReachable(world, agent, from);
	const int goal = FindNearestReachable(world, agent, to);
	std::vector<int> nodes;
	if (start < 0 || goal < 0 || !FindPath(start, goal, nodes))
	{
		return false;
	}

	std::vector<Vector3> points;
	points.reserve(nodes.size() + 1);
	for (int node : nodes)
	{
		points.push_back(m_Nodes[node].position);
	}
	points.push_back(to);

	// From each corner, jump to the farthest later point that is still in a
	// straight line, so the enemy does not zigzag through every node.
	Vector3 corner = from;
	std::size_t index = 0;
	while (index < points.size())
	{
		std::size_t farthest = index;
		for (std::size_t later = points.size() - 1; later > index; --later)
		{
			if (IsWalkable(world, agent, corner, points[later]))
			{
				farthest = later;
				break;
			}
		}
		outPoints.push_back(points[farthest]);
		corner = points[farthest];
		index = farthest + 1;
	}
	return true;
}

int WaypointGraph::GetLinkCount() const
{
	int ends = 0;
	for (const Node& node : m_Nodes)
	{
		ends += static_cast<int>(node.links.size());
	}
	return ends / 2;
}

void WaypointGraph::AddDebugShapes(DebugDraw& debugDraw) const
{
	const Color nodeColor(0.3f, 0.9f, 1.0f, 1.0f);
	const Color linkColor(0.2f, 0.5f, 0.6f, 1.0f);
	const Color blockedColor(1.0f, 0.2f, 0.2f, 1.0f);
	const Vector3 lift(0.0f, 0.05f, 0.0f);

	for (int i = 0; i < static_cast<int>(m_Nodes.size()); ++i)
	{
		const Node& node = m_Nodes[i];
		debugDraw.AddSphere(node.position + lift, 0.15f,
			node.blocked ? blockedColor : nodeColor, 8, 4);
		for (int link : node.links)
		{
			if (link > i) // each link once
			{
				debugDraw.AddLine(node.position + lift,
					m_Nodes[link].position + lift, linkColor);
			}
		}
	}
}
