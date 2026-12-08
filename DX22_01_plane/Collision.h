#pragma once

#include <SimpleMath.h>
#include <vector>

// =============================================================================
// 当たり判定
//
// ステージ(壁・床・箱)はすべて「軸にそろった箱(AABB)」で表し、
// キャラクターは「立ったカプセル」で表す。
//   - CapsuleVsAABB … カプセルと箱が重なっているか、どちらへどれだけ押し出せばよいか
//   - RayVsAABB     … レイ(光線)が箱に当たるか(視線や正面の確認に使う)
//   - CollisionWorld::MoveCapsule … 壁に沿って滑りながら動く(プレイヤーと敵が使う)
// =============================================================================

// 軸にそろった箱(Axis-Aligned Bounding Box)。回転しない箱なので判定が軽い。
struct AABB
{
	DirectX::SimpleMath::Vector3 min{ 0.0f, 0.0f, 0.0f }; // 一番小さい角(x, y, z すべて最小)
	DirectX::SimpleMath::Vector3 max{ 0.0f, 0.0f, 0.0f }; // 一番大きい角(x, y, z すべて最大)

	DirectX::SimpleMath::Vector3 GetCenter() const { return (min + max) * 0.5f; }
	// 中心から各面までの距離(大きさの半分)
	DirectX::SimpleMath::Vector3 GetExtents() const { return (max - min) * 0.5f; }
};

// カプセル = 線分 start〜end を、radius だけ太らせた形(両端が半球になる)
struct Capsule
{
	DirectX::SimpleMath::Vector3 start{ 0.0f, 0.0f, 0.0f };
	DirectX::SimpleMath::Vector3 end{ 0.0f, 0.0f, 0.0f };
	float radius = 0.5f;
};

// めり込んだカプセルを箱の外へ出す方法: normal の向きに depth だけ動かせばよい
struct CollisionContact
{
	DirectX::SimpleMath::Vector3 normal{ 0.0f, 1.0f, 0.0f }; // 押し出す向き(長さ 1)
	float depth = 0.0f;                                      // めり込んでいる深さ
};

// レイが当たった結果
struct RaycastHit
{
	float distance = 0.0f;                                   // 始点から当たった点までの距離
	DirectX::SimpleMath::Vector3 point{ 0.0f, 0.0f, 0.0f };  // 当たった点
	DirectX::SimpleMath::Vector3 normal{ 0.0f, 0.0f, 0.0f }; // 当たった面の向き
	int boxIndex = -1;                                       // 当たった箱の番号(AddBox の戻り値)
};

namespace Collision
{
	// 線分 start〜end の上で、point に一番近い点
	DirectX::SimpleMath::Vector3 ClosestPointOnSegment(
		const DirectX::SimpleMath::Vector3& start,
		const DirectX::SimpleMath::Vector3& end,
		const DirectX::SimpleMath::Vector3& point);

	// 箱の中(表面を含む)で、point に一番近い点
	DirectX::SimpleMath::Vector3 ClosestPointOnAABB(
		const AABB& box,
		const DirectX::SimpleMath::Vector3& point);

	// カプセルと箱が重なっていれば true。contact に押し出し方を入れる(null でもよい)。
	bool CapsuleVsAABB(const Capsule& capsule, const AABB& box,
		CollisionContact* contact);

	// レイと箱が maxDistance 以内で当たれば true。direction は長さ 1 にしておくこと。
	// 始点が箱の中にあるレイは当たらない扱いにする。
	bool RayVsAABB(
		const DirectX::SimpleMath::Vector3& origin,
		const DirectX::SimpleMath::Vector3& direction,
		float maxDistance,
		const AABB& box,
		float& outDistance,
		DirectX::SimpleMath::Vector3& outNormal);

	// レイとカプセルが maxDistance 以内で当たれば true(弾と敵の体)。direction は長さ 1。
	// 始点がカプセルの中にあるレイは当たらない扱いにする。
	bool RayVsCapsule(
		const DirectX::SimpleMath::Vector3& origin,
		const DirectX::SimpleMath::Vector3& direction,
		float maxDistance,
		const Capsule& capsule,
		float& outDistance,
		DirectX::SimpleMath::Vector3& outNormal);
}

// ステージの動かない当たり判定(箱の集まり)。
// キャラクターの移動と、レイの判定に使う。
class CollisionWorld
{
public:
	// MoveCapsule の結果
	struct MoveResult
	{
		DirectX::SimpleMath::Vector3 position{ 0.0f, 0.0f, 0.0f }; // 移動後の足元の位置
		bool grounded = false;   // 床に立っている
		bool hitWall = false;    // 壁に当たった
		bool hitCeiling = false; // 天井に頭をぶつけた
	};

	// 箱を追加して、その番号を返す
	int AddBox(const AABB& box);
	void Clear();
	const std::vector<AABB>& GetBoxes() const { return m_Boxes; }

	// 箱を一時的に無効にする(開いたドアなど)。無効な箱はぶつからず、レイも素通りする。
	void SetBoxEnabled(int index, bool enabled);
	bool IsBoxEnabled(int index) const;

	// 全部の箱の中で、一番近くで当たったものを hit に入れる(hit は null でもよい)
	bool Raycast(
		const DirectX::SimpleMath::Vector3& origin,
		const DirectX::SimpleMath::Vector3& direction,
		float maxDistance,
		RaycastHit* hit) const;

	// カプセルがどれか 1 つの箱とでも重なっていれば true(立ち上がれるかの確認など)
	bool OverlapCapsule(const Capsule& capsule) const;

	// 足元が feetPosition にある立ったカプセルを delta だけ動かす。
	// 何かに当たったら止まるのではなく、その面に沿って滑る。
	MoveResult MoveCapsule(
		const DirectX::SimpleMath::Vector3& feetPosition,
		float radius,
		float height,
		const DirectX::SimpleMath::Vector3& delta) const;

	// 足元の位置・半径・身長から、立ったカプセルを作る
	static Capsule MakeUprightCapsule(
		const DirectX::SimpleMath::Vector3& feetPosition,
		float radius,
		float height);

private:
	// 今の位置でめり込んでいる箱から押し出す
	void ResolvePenetration(MoveResult& result, float radius, float height) const;

	std::vector<AABB> m_Boxes;
	std::vector<bool> m_Enabled; // m_Boxes と同じ番号で、その箱が有効か
};
