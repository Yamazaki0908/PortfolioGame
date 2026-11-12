#include "EnemyPerception.h"

#include <algorithm>
#include <cmath>

#include "Collision.h"
#include "Player.h"
#include "SceneLighting.h"

using DirectX::SimpleMath::Vector3;

namespace
{
	constexpr float kRadToDeg = 57.2957795f;

	float Saturate(float value)
	{
		return std::clamp(value, 0.0f, 1.0f);
	}

	float Lerp(float a, float b, float t)
	{
		return a + (b - a) * t;
	}

	// from から to が見通せるか(途中に当たり判定の箱がないか)をレイで調べる。
	// 目標点のすぐ手前(0.05)までにぶつかったら「さえぎられている」とする。
	bool HasLineOfSight(const CollisionWorld& world, const Vector3& from, const Vector3& to)
	{
		Vector3 direction = to - from;
		const float distance = direction.Length();
		if (distance < 0.001f)
		{
			return true;
		}
		direction /= distance;

		RaycastHit hit;
		if (world.Raycast(from, direction, distance, &hit))
		{
			return hit.distance >= distance - 0.05f;
		}
		return true;
	}
}

namespace EnemyPerception
{
	SightResult Evaluate(
		const Settings& settings,
		const CollisionWorld& world,
		const SceneLighting* lighting,
		const Player& player,
		const Vector3& eye,
		const Vector3& facing)
	{
		SightResult result;
		const Vector3 feet = player.GetTransform().position;
		const float height = player.GetCurrentHeight();

		// ---------------------------------------------------------------------
		// 1. 距離と角度
		// ---------------------------------------------------------------------
		const Vector3 chest = feet + Vector3(0.0f, height * 0.55f, 0.0f);
		result.distance = Vector3::Distance(eye, chest);

		// 角度は水平面だけで見る(見上げる・見下ろすは気にしない)
		Vector3 flatToPlayer(chest.x - eye.x, 0.0f, chest.z - eye.z);
		const float flatDistance = flatToPlayer.Length();
		float cosAngle = 1.0f;
		if (flatDistance > 0.001f)
		{
			flatToPlayer /= flatDistance;
			cosAngle = std::clamp(flatToPlayer.Dot(facing), -1.0f, 1.0f);
		}
		result.angleDeg = std::acos(cosAngle) * kRadToDeg;
		result.inCone = result.angleDeg <= settings.viewHalfAngleDeg;
		result.inNearSense = flatDistance <= settings.nearSenseDistance;

		// ---------------------------------------------------------------------
		// 2. 遮蔽: 頭・胸・ひざの 3 点へレイを飛ばす
		//    しゃがむと height が下がって頭の点も低くなるので、低い木箱の裏に
		//    隠れられる(W4 で作ったしゃがみがここで効いてくる)。
		// ---------------------------------------------------------------------
		result.bodyPoints[0] = feet + Vector3(0.0f, (std::max)(height - 0.25f, 0.3f), 0.0f); // 頭
		result.bodyPoints[1] = chest;                                                       // 胸
		result.bodyPoints[2] = feet + Vector3(0.0f, 0.3f, 0.0f);                            // ひざ

		int visibleCount = 0;
		for (int i = 0; i < kBodyPointCount; ++i)
		{
			result.bodyPointVisible[i] = HasLineOfSight(world, eye, result.bodyPoints[i]);
			visibleCount += result.bodyPointVisible[i] ? 1 : 0;
		}
		result.visibleFraction = static_cast<float>(visibleCount) / kBodyPointCount;

		// ---------------------------------------------------------------------
		// 3. 明るさ
		//    a) ライトがプレイヤーの位置をどれだけ照らしているか
		//       (SceneLighting::SampleBrightness はシェーダーと同じ式なので、
		//        画面で暗く見える場所は判定でもちゃんと暗い)
		//    b) 懐中電灯を点けていると、その光源自体が目立つ
		// ---------------------------------------------------------------------
		float light = 0.0f;
		if (lighting != nullptr)
		{
			result.sceneBrightness = lighting->SampleBrightness(chest);
			light = result.sceneBrightness;

			if (player.IsFlashlightOn() && lighting->IsFlashEnabled())
			{
				const Vector3 flashPosition = player.GetFlashlightPosition();
				result.flashlightVisible = HasLineOfSight(world, eye, flashPosition);
				if (result.flashlightVisible)
				{
					// 光の円錐の中に敵の目が入っているほど(照らされているほど)まぶしい
					light += settings.beaconBrightness +
						settings.beaconInBeamBrightness * lighting->SampleFlashCone(eye);
				}
			}
		}
		result.brightness = Saturate(light / (std::max)(settings.fullBrightness, 0.001f));

		// 暗いほど「見える距離」が短くなり、「見えやすさ」も下がる
		result.effectiveViewDistance = settings.viewDistance *
			Lerp(settings.darkViewScale, 1.0f, result.brightness);
		const float lightFactor = Lerp(settings.darkVisibility, 1.0f, result.brightness);

		// ---------------------------------------------------------------------
		// 4. 体が見えたときの score
		// ---------------------------------------------------------------------
		float bodyScore = 0.0f;
		if (result.visibleFraction > 0.0f)
		{
			if (result.inNearSense)
			{
				// すぐ近くなら、暗くても向きに関係なく気配で気づく
				bodyScore = result.visibleFraction * (std::max)(lightFactor, 0.8f);
			}
			else if (result.inCone && result.distance <= result.effectiveViewDistance)
			{
				// 遠いほど、視界の端ほど気づきにくい
				const float distanceFactor =
					1.0f - 0.7f * (result.distance / result.effectiveViewDistance);
				const float angleFactor =
					Lerp(1.0f, 0.5f, result.angleDeg / settings.viewHalfAngleDeg);
				bodyScore = result.visibleFraction * lightFactor * distanceFactor * angleFactor;
			}
		}

		if (bodyScore > 0.0f)
		{
			// プレイヤーの動き方で見つかりやすさを変える
			if (player.IsCrouching())
			{
				bodyScore *= settings.crouchFactor;
			}
			switch (player.GetMoveState())
			{
			case Player::MoveState::Idle:
			case Player::MoveState::Crouch:
				bodyScore *= settings.idleFactor;
				break;
			case Player::MoveState::Run:
				bodyScore *= settings.runFactor;
				break;
			default:
				break;
			}
			result.bodySeen = true;
			result.score = Saturate(bodyScore);
			result.seenPosition = feet;
			return result;
		}

		// ---------------------------------------------------------------------
		// 5. 体は見えないが、懐中電灯の光だけ見えたとき
		//    (例: 木箱の裏にしゃがんでいるのに、ライトを点けっぱなし)
		//    光は暗闇でも遠くから見えるので、距離は明るさに関係なく viewDistance で判定。
		// ---------------------------------------------------------------------
		if (result.flashlightVisible)
		{
			const Vector3 flashPosition = player.GetFlashlightPosition();
			Vector3 flatToLight(flashPosition.x - eye.x, 0.0f, flashPosition.z - eye.z);
			const float lightDistance = flatToLight.Length();
			const bool lightInCone = lightDistance < 0.001f ||
				std::acos(std::clamp(flatToLight.Dot(facing) / lightDistance, -1.0f, 1.0f)) * kRadToDeg
					<= settings.viewHalfAngleDeg;

			if (lightInCone && lightDistance <= settings.viewDistance)
			{
				result.lightGlimpse = true;
				result.score = settings.lightGlimpseScore *
					(1.0f - 0.5f * lightDistance / settings.viewDistance);
				result.seenPosition = Vector3(flashPosition.x, feet.y, flashPosition.z);
			}
		}
		return result;
	}
}
