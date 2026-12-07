#include "Collision.h"

#include <algorithm>
#include <cfloat>
#include <cmath>

using DirectX::SimpleMath::Vector3;

namespace
{
	// ほぼ 0 とみなす小さな値(0 での割り算を防ぐ)
	constexpr float kEpsilon = 0.000001f;

	// 押し出すときに少しだけ余分に離す距離。
	// ぴったり表面の上に置くと、次の判定でまた「めり込んでいる」と判定されやすいため。
	constexpr float kSkinWidth = 0.0001f;

	// 押し出す向き(法線)の y がこれより大きければ「床に立っている」とみなす。
	// 0.7 は約 45 度。これより急な面は壁として扱う。
	constexpr float kGroundNormalY = 0.7f;

	// めり込み解消を何回まで繰り返すか(角で 2 つの箱に同時に当たったときなど)
	constexpr int kMaxResolveIterations = 4;
	// 1 回の移動を最大で何分割するか(すごく速い移動でも処理が重くなりすぎないように)
	constexpr int kMaxMoveSteps = 64;

	// ベクトルの x / y / z を番号(0 / 1 / 2)で取り出す。軸ごとのループで使う。
	float GetAxis(const Vector3& v, int axis)
	{
		return axis == 0 ? v.x : (axis == 1 ? v.y : v.z);
	}

	// 指定した軸の向きの単位ベクトルを作る(例: axis=1, sign=-1 なら (0, -1, 0))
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
	// 線分 start〜end の上で、point に一番近い点を返す。
	// point を線分の向きに投影して、その位置を 0〜1 の範囲に収めている。
	Vector3 ClosestPointOnSegment(
		const Vector3& start, const Vector3& end, const Vector3& point)
	{
		const Vector3 segment = end - start;
		const float lengthSquared = segment.LengthSquared();
		if (lengthSquared < kEpsilon)
		{
			return start; // 線分の長さがほぼ 0(点と同じ)
		}

		// t = 0 なら start、t = 1 なら end
		const float t = std::clamp(
			(point - start).Dot(segment) / lengthSquared, 0.0f, 1.0f);
		return start + segment * t;
	}

	// 箱の中(表面を含む)で point に一番近い点を返す。
	// 軸ごとに box.min〜box.max の範囲に収めるだけでよい(箱が軸にそろっているため)。
	Vector3 ClosestPointOnAABB(const AABB& box, const Vector3& point)
	{
		return Vector3(
			std::clamp(point.x, box.min.x, box.max.x),
			std::clamp(point.y, box.min.y, box.max.y),
			std::clamp(point.z, box.min.z, box.max.z));
	}

	// カプセルと箱が重なっているかを調べる。
	// カプセルは「線分を radius だけ太らせた形」なので、
	// 線分と箱の一番近い 2 点の距離が radius より短ければ重なっている。
	bool CapsuleVsAABB(
		const Capsule& capsule, const AABB& box, CollisionContact* contact)
	{
		// 線分上の点 → 箱の上の一番近い点 → 線分上の一番近い点 … と交互に求めると、
		// 両方とも凸な形なので一番近い 2 点にすぐ近づく。キャラクターの大きさなら 4〜5 回で十分。
		Vector3 onSegment = ClosestPointOnSegment(
			capsule.start, capsule.end, box.GetCenter());
		Vector3 onBox = ClosestPointOnAABB(box, onSegment);
		for (int i = 0; i < 4; ++i)
		{
			onSegment = ClosestPointOnSegment(
				capsule.start, capsule.end, onBox);
			onBox = ClosestPointOnAABB(box, onSegment);
		}

		// 2 点の距離が半径以上なら離れている(平方根を取らずに 2 乗どうしで比べる)
		const Vector3 separation = onSegment - onBox;
		const float distanceSquared = separation.LengthSquared();
		const float radius = capsule.radius;
		if (distanceSquared >= radius * radius)
		{
			return false;
		}

		// 重なっているかだけ知りたいとき(contact が null)はここで終わり
		if (contact == nullptr)
		{
			return true;
		}

		if (distanceSquared > kEpsilon * kEpsilon)
		{
			// 箱から線分へ向かう向きに、足りない分(半径 - 距離)だけ押し出せばよい
			const float distance = std::sqrt(distanceSquared);
			contact->normal = separation / distance;
			contact->depth = radius - distance;
			return true;
		}

		// 線分そのものが箱の中に入っている(距離が 0 で向きが決まらない)。
		// x / y / z の 6 方向それぞれについて「外に出るのに必要な距離」を計算し、
		// 一番短く済む方向へ押し出す。
		float bestDepth = FLT_MAX;
		for (int axis = 0; axis < 3; ++axis)
		{
			// この軸で見たカプセルの範囲(線分の両端 ± 半径)
			const float capsuleMin =
				(std::min)(GetAxis(capsule.start, axis), GetAxis(capsule.end, axis)) - radius;
			const float capsuleMax =
				(std::max)(GetAxis(capsule.start, axis), GetAxis(capsule.end, axis)) + radius;

			// + 方向へ押し出すなら、カプセルの下端が箱の上端を越えるまで
			const float pushPositive = GetAxis(box.max, axis) - capsuleMin;
			if (pushPositive < bestDepth)
			{
				bestDepth = pushPositive;
				contact->normal = AxisVector(axis, 1.0f);
			}

			// - 方向へ押し出すなら、カプセルの上端が箱の下端を下回るまで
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

	// レイ(origin から direction へ伸びる半直線)と箱が当たるかを調べる。
	bool RayVsAABB(
		const Vector3& origin,
		const Vector3& direction,
		float maxDistance,
		const AABB& box,
		float& outDistance,
		Vector3& outNormal)
	{
		// スラブ法: 箱を「x の 2 枚の面の間」「y の 2 枚の面の間」「z の 2 枚の面の間」
		// という 3 つの板(スラブ)の重なりと考える。
		// レイが 3 つの板すべての中にいる区間 [tEnter, tExit] があれば当たっている。
		float tEnter = 0.0f;       // 箱に入る距離(3 つの板に入る距離のうち一番遠いもの)
		float tExit = maxDistance; // 箱から出る距離(3 つの板から出る距離のうち一番近いもの)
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
				// この軸の向きに進まないレイ。始点が板の外なら絶対に当たらない
				if (o < boxMin || o > boxMax)
				{
					return false;
				}
				continue;
			}

			// この軸の 2 枚の面に届く距離
			float tNear = (boxMin - o) / d;
			float tFar = (boxMax - o) / d;
			// + 方向に進むレイは min 側の面から入る。その面の法線は - 方向。
			Vector3 nearNormal = AxisVector(axis, -1.0f);
			if (tNear > tFar)
			{
				// - 方向に進むレイは max 側の面から入る
				std::swap(tNear, tFar);
				nearNormal = AxisVector(axis, 1.0f);
			}

			if (tNear > tEnter)
			{
				tEnter = tNear;
				enterNormal = nearNormal; // 最後に入った板の面が、当たった面
				entered = true;
			}
			tExit = (std::min)(tExit, tFar);
			if (tEnter > tExit)
			{
				return false; // 入る前に出てしまう = 当たっていない
			}
		}

		// 始点がもともと箱の中にある場合は「当たった」と扱わない
		if (!entered)
		{
			return false;
		}

		outDistance = tEnter;
		outNormal = enterNormal;
		return true;
	}

	bool RayVsCapsule(
		const Vector3& origin,
		const Vector3& direction,
		float maxDistance,
		const Capsule& capsule,
		float& outDistance,
		Vector3& outNormal)
	{
		// 始点がカプセルの中なら当たらない扱い
		const float radiusSq = capsule.radius * capsule.radius;
		if ((origin - ClosestPointOnSegment(capsule.start, capsule.end, origin)).LengthSquared() <= radiusSq)
		{
			return false;
		}

		// 球(中心 center)とレイの、手前の交点までの距離。当たらなければ負の値
		auto raySphere = [&](const Vector3& center)
		{
			const Vector3 oc = origin - center;
			const float b = oc.Dot(direction);
			const float c = oc.LengthSquared() - radiusSq;
			const float h = b * b - c;
			return h < 0.0f ? -1.0f : -b - std::sqrt(h);
		};

		// 1. 胴(線分を軸にした円柱)と当たるか。軸に沿った成分を除いた 2 次方程式を解く
		const Vector3 axis = capsule.end - capsule.start;
		const Vector3 oa = origin - capsule.start;
		const float axisSq = axis.LengthSquared();
		const float axisDir = axis.Dot(direction);
		const float axisOa = axis.Dot(oa);
		float t = -1.0f;
		const float a = axisSq - axisDir * axisDir;
		if (a > 0.000001f)
		{
			const float b = axisSq * oa.Dot(direction) - axisOa * axisDir;
			const float c = axisSq * oa.LengthSquared() - axisOa * axisOa - radiusSq * axisSq;
			const float h = b * b - a * c;
			if (h >= 0.0f)
			{
				const float hit = (-b - std::sqrt(h)) / a;
				const float along = axisOa + hit * axisDir; // 当たった点が軸のどこか(0〜axisSq なら胴)
				if (along > 0.0f && along < axisSq)
				{
					t = hit;
				}
			}
		}
		// 2. 胴で当たらなければ、両端の半球
		if (t < 0.0f)
		{
			const float t0 = raySphere(capsule.start);
			const float t1 = raySphere(capsule.end);
			if (t0 >= 0.0f && (t1 < 0.0f || t0 < t1)) { t = t0; }
			else if (t1 >= 0.0f) { t = t1; }
		}
		if (t < 0.0f || t > maxDistance)
		{
			return false;
		}

		outDistance = t;
		const Vector3 point = origin + direction * t;
		outNormal = point - ClosestPointOnSegment(capsule.start, capsule.end, point);
		outNormal.Normalize();
		return true;
	}
}

int CollisionWorld::AddBox(const AABB& box)
{
	// min と max が逆に渡されても大丈夫なように、軸ごとに小さい方・大きい方へそろえる
	AABB sorted;
	sorted.min = Vector3::Min(box.min, box.max);
	sorted.max = Vector3::Max(box.min, box.max);
	m_Boxes.push_back(sorted);
	m_Enabled.push_back(true);
	return static_cast<int>(m_Boxes.size()) - 1;
}

void CollisionWorld::Clear()
{
	m_Boxes.clear();
	m_Enabled.clear();
}

void CollisionWorld::SetBoxEnabled(int index, bool enabled)
{
	if (index >= 0 && index < static_cast<int>(m_Enabled.size()))
	{
		m_Enabled[index] = enabled;
	}
}

bool CollisionWorld::IsBoxEnabled(int index) const
{
	return index >= 0 && index < static_cast<int>(m_Enabled.size()) && m_Enabled[index];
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

	// 全部の箱と調べて、一番近くで当たったものを返す。
	// 調べる最大距離を「今までで一番近い距離」に縮めていくので、遠い箱はすぐ外れる。
	bool found = false;
	float nearest = maxDistance;
	for (std::size_t i = 0; i < m_Boxes.size(); ++i)
	{
		if (!m_Enabled[i])
		{
			continue; // 開いたドアなど、無効な箱はレイが素通りする
		}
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
	// どれか 1 つの(有効な)箱とでも重なっていれば true
	for (std::size_t i = 0; i < m_Boxes.size(); ++i)
	{
		if (m_Enabled[i] && Collision::CapsuleVsAABB(capsule, m_Boxes[i], nullptr))
		{
			return true;
		}
	}
	return false;
}

Capsule CollisionWorld::MakeUprightCapsule(
	const Vector3& feetPosition, float radius, float height)
{
	// 足元から height の高さまでの、まっすぐ立ったカプセルを作る。
	// 線分の下端は足元から radius 上(下の半球の中心)、上端は頭から radius 下。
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

	// 大きな移動を一度にすると、薄い壁を飛び越えてすり抜けてしまう。
	// そこで 1 歩が半径の半分以下になるように分割して、1 歩ごとにめり込みを直す。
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
	// 押し出した結果、別の箱にめり込むこともあるので、何も押し出さなくなるまで繰り返す
	for (int iteration = 0; iteration < kMaxResolveIterations; ++iteration)
	{
		bool pushed = false;
		for (std::size_t i = 0; i < m_Boxes.size(); ++i)
		{
			if (!m_Enabled[i])
			{
				continue;
			}
			const Capsule capsule =
				MakeUprightCapsule(result.position, radius, height);
			CollisionContact contact;
			if (!Collision::CapsuleVsAABB(capsule, m_Boxes[i], &contact))
			{
				continue;
			}

			// 面の向き(法線)に押し出すと、面にめり込む方向の動きだけが打ち消され、
			// 面に沿った方向の動きは残る。これで「壁に沿って滑る」動きになる。
			result.position += contact.normal * (contact.depth + kSkinWidth);
			pushed = true;

			// 押し出した向きで、床・天井・壁のどれに当たったかを分ける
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
