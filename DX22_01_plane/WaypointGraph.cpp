#include "WaypointGraph.h"

#include <algorithm>
#include <cfloat>
#include <cmath>
#include <cstdio>
#include <functional>
#include <queue>
#include <utility>

#include "Collision.h"
#include "DebugDraw.h"

using DirectX::SimpleMath::Color;
using DirectX::SimpleMath::Vector3;

namespace
{
	// 床の上に立っているだけで「床に触れている」と判定されないように、
	// カプセルを少しだけ浮かせて調べる
	constexpr float kFloorClearance = 0.05f;

	// 高さを無視した、床の上での距離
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
	// from から to までを細かく区切って、それぞれの位置にカプセルを置いてみる。
	// 半径の半分ずつ進めれば、間に薄い壁があっても見逃さない。
	const float step = (std::max)(agent.radius * 0.5f, 0.05f);
	const int samples = (std::max)(1, static_cast<int>(std::ceil(distance / step)));

	for (int i = 0; i <= samples; ++i)
	{
		const float t = static_cast<float>(i) / static_cast<float>(samples);
		const Vector3 point = Vector3::Lerp(from, to, t) + lift;
		if (world.OverlapCapsule(
			CollisionWorld::MakeUprightCapsule(point, agent.radius, agent.height)))
		{
			return false; // どこか 1 か所でも何かに触れたら通れない
		}
	}
	return true;
}

void WaypointGraph::Build(const CollisionWorld& world, const Agent& agent,
	float maxLinkDistance)
{
	// まず、各地点にキャラクターが入りきるかを調べる(from と to が同じ点 = その場所だけ調べる)
	for (Node& node : m_Nodes)
	{
		node.links.clear();
		node.blocked = !IsWalkable(world, agent, node.position, node.position);
	}

	// すべての地点の組み合わせを調べて、近くてまっすぐ歩ける 2 点をつなぐ。
	// リンクは双方向(a から b へ行けるなら b から a へも行ける)。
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
				continue; // 遠すぎる 2 点はつながない(線が多くなりすぎるのを防ぐ)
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
	// 近い順に並べて、最初に「まっすぐ歩いて行ける」地点を選ぶ。
	// 一番近くても、壁の向こう側にある地点は選ばない。
	std::vector<std::pair<float, int>> candidates; // (距離, 地点の番号)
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

// -----------------------------------------------------------------------------
// A*(エースター)
//
// 「スタートからここまでの距離(cost)」+「ここからゴールまでの直線距離(予想)」
// が小さい地点から順に調べていく。ゴールに近そうな方向を優先して調べるので、
// 全部の地点を調べる方法(ダイクストラ法)より速く最短の道が見つかる。
// 直線距離は実際の道のりより長くなることがないので、最短の道が必ず見つかる。
// -----------------------------------------------------------------------------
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

	std::vector<float> cost(count, FLT_MAX); // スタートからの今わかっている最短距離
	std::vector<int> parent(count, -1);      // どの地点から来たか(道を後からたどるため)
	std::vector<bool> closed(count, false);  // もう調べ終わった地点

	// これから調べる地点の候補(open リスト)。
	// priority_queue に greater を渡すと、値(予想の合計距離)が小さいものから取り出せる。
	using Entry = std::pair<float, int>; // (予想の合計距離, 地点の番号)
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
			// もっと短い道で先に調べ終わっている(古い候補が残っていた)
			continue;
		}
		closed[current] = true;
		++m_LastExpanded;

		if (current == goal)
		{
			// ゴールから parent を逆にたどって、最後に順番をひっくり返す
			for (int node = goal; node != -1; node = parent[node])
			{
				outPath.push_back(node);
			}
			std::reverse(outPath.begin(), outPath.end());
			return true;
		}

		// つながっている地点について、今の地点を通った方が近ければ記録を更新する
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
	return false; // 候補がなくなった = ゴールにつながっていない
}

bool WaypointGraph::FindPath(const CollisionWorld& world, const Agent& agent,
	const Vector3& from, const Vector3& to, std::vector<Vector3>& outPoints) const
{
	outPoints.clear();

	// 間に何もなければ、グラフを使わずにまっすぐ向かう
	if (IsWalkable(world, agent, from, to))
	{
		outPoints.push_back(to);
		return true;
	}

	// 今いる場所と目的地の近くの地点からグラフに入り、A* で地点の間の道を探す
	const int start = FindNearestReachable(world, agent, from);
	const int goal = FindNearestReachable(world, agent, to);
	std::vector<int> nodes;
	if (start < 0 || goal < 0 || !FindPath(start, goal, nodes))
	{
		return false;
	}

	// 地点の番号を位置に直し、最後に目的地そのものを足す
	std::vector<Vector3> points;
	points.reserve(nodes.size() + 1);
	for (int node : nodes)
	{
		points.push_back(m_Nodes[node].position);
	}
	points.push_back(to);

	// 角を省く: 今の位置から、まっすぐ行ける一番先の点まで飛ばす。
	// これで地点を 1 つずつジグザグにたどらず、なめらかに歩ける。
	Vector3 corner = from;
	std::size_t index = 0;
	while (index < points.size())
	{
		std::size_t farthest = index;
		// 一番先の点から手前に向かって、最初にまっすぐ行けた点を選ぶ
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
	// 各地点のリンクを合計すると、1 本のリンクを両端で 2 回数えているので半分にする
	int ends = 0;
	for (const Node& node : m_Nodes)
	{
		ends += static_cast<int>(node.links.size());
	}
	return ends / 2;
}

void WaypointGraph::AddDebugShapes(DebugDraw& debugDraw) const
{
	const Color nodeColor(0.3f, 0.9f, 1.0f, 1.0f);    // 地点: 水色
	const Color linkColor(0.2f, 0.5f, 0.6f, 1.0f);    // リンク: 暗い水色
	const Color blockedColor(1.0f, 0.2f, 0.2f, 1.0f); // 入りきらない地点: 赤
	const Vector3 lift(0.0f, 0.05f, 0.0f);            // 床に埋もれないように少し浮かせる

	for (int i = 0; i < static_cast<int>(m_Nodes.size()); ++i)
	{
		const Node& node = m_Nodes[i];
		debugDraw.AddSphere(node.position + lift, 0.15f,
			node.blocked ? blockedColor : nodeColor, 8, 4);
		for (int link : node.links)
		{
			if (link > i) // 同じリンクを 2 回描かないように、番号の大きい側へだけ描く
			{
				debugDraw.AddLine(node.position + lift,
					m_Nodes[link].position + lift, linkColor);
			}
		}
	}
}

int WaypointGraph::CountGroups() const
{
	// 入りきらない地点を除いて、リンクをたどって行ける地点を 1 つのグループとして数える
	const int count = static_cast<int>(m_Nodes.size());
	std::vector<int> group(count, -1);
	int groups = 0;
	for (int start = 0; start < count; ++start)
	{
		if (m_Nodes[start].blocked || group[start] >= 0)
		{
			continue;
		}
		std::vector<int> stack{ start };
		group[start] = groups;
		while (!stack.empty())
		{
			const int current = stack.back();
			stack.pop_back();
			for (int link : m_Nodes[current].links)
			{
				if (group[link] < 0)
				{
					group[link] = groups;
					stack.push_back(link);
				}
			}
		}
		++groups;
	}
	return groups;
}

void WaypointGraph::PrintReport() const
{
	std::printf("Waypoints: %d nodes, %d links, %d groups\n",
		static_cast<int>(m_Nodes.size()), GetLinkCount(), CountGroups());
	for (int i = 0; i < static_cast<int>(m_Nodes.size()); ++i)
	{
		const Node& node = m_Nodes[i];
		if (node.blocked || node.links.empty())
		{
			std::printf("  node %d (%.1f, %.1f): %s\n", i, node.position.x, node.position.z,
				node.blocked ? "blocked (inside something)" : "no links");
		}
	}
	std::fflush(stdout);
}
