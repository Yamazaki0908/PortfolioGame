#pragma once

#include <SimpleMath.h>
#include <vector>

class CollisionWorld;
class DebugDraw;

// =============================================================================
// ウェイポイントグラフ(敵の道案内)
//
// 床の上に「通れる地点(ノード)」を手で置き、地点どうしを線(リンク)でつなぐ。
// 敵はこのグラフの上を A* で探して、遠くの目的地までの道を見つける。
//
// リンクは Build で自動的に作る。「その 2 点の間を、敵と同じ大きさのカプセルが
// 何にもぶつからずに通れるか」を調べてつなぐので、置く人は地点を置くだけでよい。
// =============================================================================
class WaypointGraph
{
public:
	struct Node
	{
		DirectX::SimpleMath::Vector3 position{ 0.0f, 0.0f, 0.0f }; // 地点の位置(床の高さ)
		std::vector<int> links;  // つながっている地点の番号
		bool blocked = false;    // この地点にキャラクターが入りきらない(壁に埋まっている)
	};

	// 通れるかを調べるときのキャラクターの大きさ
	struct Agent
	{
		float radius = 0.4f;
		float height = 1.8f;
	};

	// 地点を追加して、その番号を返す
	int AddNode(const DirectX::SimpleMath::Vector3& position);
	void Clear();

	// リンクを全部作り直す。2 点の距離が maxLinkDistance 以下で、
	// agent がまっすぐ歩いて通れるならつなぐ。
	void Build(const CollisionWorld& world, const Agent& agent, float maxLinkDistance);

	// from から to まで、立ったカプセルが床の上をまっすぐ滑って、
	// 何にも触れずに行けるなら true(高さの違いは見ない)
	static bool IsWalkable(const CollisionWorld& world, const Agent& agent,
		const DirectX::SimpleMath::Vector3& from,
		const DirectX::SimpleMath::Vector3& to);

	// position からまっすぐ歩いて行ける地点のうち、一番近いものの番号(なければ -1)
	int FindNearestReachable(const CollisionWorld& world, const Agent& agent,
		const DirectX::SimpleMath::Vector3& position) const;

	// A* で地点 start から goal までの最短の道を探す。
	// outPath には通る地点の番号が start から goal まで(両端を含む)入る。
	bool FindPath(int start, int goal, std::vector<int>& outPath) const;

	// 位置 from から to までの、実際に歩く点の列を作る。
	// 近くの地点からグラフに入って A* で探し、まっすぐ行ける区間は途中の点を省く。
	// 最後の点は必ず to になる。
	bool FindPath(const CollisionWorld& world, const Agent& agent,
		const DirectX::SimpleMath::Vector3& from,
		const DirectX::SimpleMath::Vector3& to,
		std::vector<DirectX::SimpleMath::Vector3>& outPoints) const;

	const std::vector<Node>& GetNodes() const { return m_Nodes; }
	int GetLinkCount() const;
	// 直前の A* で調べた地点の数(デバッグ表示用。少ないほど効率よく探せている)
	int GetLastExpandedCount() const { return m_LastExpanded; }

	// 地点(水色の球)とリンク(線)を描く。入りきらない地点は赤。
	void AddDebugShapes(DebugDraw& debugDraw) const;

	// つながっている地点のまとまり(グループ)の数。閉じた扉の向こうは別のグループになる
	int CountGroups() const;
	// 地点・リンク・グループの数と、入りきらない地点・どこともつながらない地点をコンソールに出す
	// (地点を置き直したときの確認用)
	void PrintReport() const;

private:
	std::vector<Node> m_Nodes;
	// const な FindPath の中で数を更新するので mutable にしている
	mutable int m_LastExpanded = 0;
};
