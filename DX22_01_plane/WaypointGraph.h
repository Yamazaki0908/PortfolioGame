#pragma once

#include <SimpleMath.h>
#include <vector>

class CollisionWorld;
class DebugDraw;

// Hand-placed points on the floor joined into a graph that enemies search
// with A*. Links are made automatically wherever a character fits between
// two points, so level designers only have to place the points.
class WaypointGraph
{
public:
	struct Node
	{
		DirectX::SimpleMath::Vector3 position{ 0.0f, 0.0f, 0.0f };
		std::vector<int> links;
		bool blocked = false; // a character does not fit at this point
	};

	// Size of the character the links are checked for.
	struct Agent
	{
		float radius = 0.4f;
		float height = 1.8f;
	};

	int AddNode(const DirectX::SimpleMath::Vector3& position);
	void Clear();

	// Rebuilds every link: two points are linked when they are at most
	// maxLinkDistance apart and the agent can walk straight between them.
	void Build(const CollisionWorld& world, const Agent& agent, float maxLinkDistance);

	// True when an upright capsule can slide from 'from' to 'to' along the
	// floor without touching anything. Only the horizontal path is checked.
	static bool IsWalkable(const CollisionWorld& world, const Agent& agent,
		const DirectX::SimpleMath::Vector3& from,
		const DirectX::SimpleMath::Vector3& to);

	// Closest usable node the agent can walk to in a straight line, or -1.
	int FindNearestReachable(const CollisionWorld& world, const Agent& agent,
		const DirectX::SimpleMath::Vector3& position) const;

	// A* over node indices. outPath runs from start to goal, both included.
	bool FindPath(int start, int goal, std::vector<int>& outPath) const;

	// Walkable point list from 'from' to 'to': joins the graph at the nearest
	// reachable nodes, then drops corners that can be cut in a straight line.
	// The last point is always 'to'.
	bool FindPath(const CollisionWorld& world, const Agent& agent,
		const DirectX::SimpleMath::Vector3& from,
		const DirectX::SimpleMath::Vector3& to,
		std::vector<DirectX::SimpleMath::Vector3>& outPoints) const;

	const std::vector<Node>& GetNodes() const { return m_Nodes; }
	int GetLinkCount() const;
	// Nodes A* looked at in the most recent search, for the debug UI.
	int GetLastExpandedCount() const { return m_LastExpanded; }

	void AddDebugShapes(DebugDraw& debugDraw) const;

private:
	std::vector<Node> m_Nodes;
	mutable int m_LastExpanded = 0;
};
