#include "StageLights.h"

#include "BoxObject.h"
#include "Scene.h"
#include "SceneLighting.h"
#include "StaticModel.h"

#include <algorithm>
#include <cmath>
#include <cstdio>

using DirectX::SimpleMath::Color;
using DirectX::SimpleMath::Matrix;
using DirectX::SimpleMath::Vector3;

namespace
{
	constexpr float kCeilingHeight = 4.5f; // 壁の高さ。コードはここから吊るす

	// 吊りランタン(Poly Haven の Brass Diya Lantern、CC0)。タイトル画面のものと同じモデル
	constexpr const char* kLanternModelPath = "assets/model/lamp/brass_diya_lantern/brass_diya_lantern_2k.fbx";
	constexpr const char* kLanternTexturePath = "assets/model/lamp/brass_diya_lantern/textures/brass_diya_lantern_diff_2k.jpg";
	constexpr const char* kLanternBody = "brass_diya_lantern";
	constexpr const char* kLanternGlass = "brass_diya_lantern_glass";
	constexpr const char* kLanternFlame = "brass_diya_lantern_flame";

	// シャンデリア(Poly Haven の Chandelier 03、CC0)。燭台の形をした金属の枠と、ろうそく形の電球。
	// 電球はガラスのマテリアル(Chandelier_03_glass)でできているので、ここを光らせる
	// (Chandelier_03_bulb というマテリアルもあるが、使っているメッシュはない)
	constexpr const char* kChandelierModelPath = "assets/model/lamp/Chandelier_03_2k.fbx/Chandelier_03_2k.fbx";
	constexpr const char* kChandelierTexturePath = "assets/model/lamp/Chandelier_03_2k.fbx/textures/Chandelier_03_diff_2k.jpg";
	constexpr const char* kChandelierBody = "Chandelier_03";
	constexpr const char* kChandelierBulb = "Chandelier_03_glass";

	constexpr float kGlassAlpha = 0.3f;
	const Vector3 kFlameColor(1.0f, 0.62f, 0.30f); // 炎の光の色(タイトルのランタンと同じ)
	const Vector3 kBulbColor(1.0f, 0.78f, 0.50f);  // 古い電球の光の色(炎より少し白い)
	constexpr float kFlameGlow = 2.0f; // 炎・電球そのものの明るさ(加算する色の倍率)
	constexpr float kBulbGlow = 2.5f;

	// 置く場所。部屋の箱は、壁の真ん中の線(床を区切った線)にそろえる
	struct FixtureDesc
	{
		const char* name;
		StageLights::Kind kind;
		StageLights::Mood mood;
		Vector3 hook;
		float size;
		Vector3 roomMin;
		Vector3 roomMax;
	};
	const Vector3 kHallwayMin(-12.0f, -1.0f, -4.0f);
	const Vector3 kHallwayMax(26.0f, 5.0f, 0.0f);
	// 明るい部屋と暗い部屋が交互に来るようにする。玄関(タイトルのランタンが割れる)・書斎・寝室・台所は
	// 懐中電灯だけの暗い部屋として残す
	const FixtureDesc kFixtures[] =
	{
		// ---- 廊下: 3 つを間をあけて吊るし、明かりの間は暗いままにする ----
		// 玄関の出入口を出てすぐ。真っ暗な玄関から、出入口の向こうに明かりが見える
		{ u8"廊下(西)のランタン", StageLights::Kind::Lantern, StageLights::Mood::Steady,
			Vector3(-8.0f, 3.4f, -2.0f), 0.9f, kHallwayMin, kHallwayMax },
		// 倉庫と出口ホールの出入口の間
		{ u8"廊下(中)のランタン", StageLights::Kind::Lantern, StageLights::Mood::Steady,
			Vector3(7.5f, 3.4f, -2.0f), 0.9f, kHallwayMin, kHallwayMax },
		// 礼拝堂の扉の前。消えかけていて、ときどき真っ暗になる
		{ u8"廊下(東)のランタン", StageLights::Kind::Lantern, StageLights::Mood::Dying,
			Vector3(21.0f, 3.4f, -2.0f), 0.9f, kHallwayMin, kHallwayMax },

		// 出口ホールの真ん中(2 本の柱の間)。脱出の扉がある部屋だけ、少し広く照らす
		{ u8"出口ホールのシャンデリア", StageLights::Kind::Chandelier, StageLights::Mood::Faulty,
			Vector3(6.0f, 3.9f, 5.0f), 1.1f, Vector3(0.0f, -1.0f, 0.0f), Vector3(12.0f, 5.0f, 10.0f) },

		// 倉庫の西側、2 つの棚の間の通路。奥の小部屋(鍵がある)までは届かないようにしてある
		{ u8"倉庫のランタン", StageLights::Kind::Lantern, StageLights::Mood::Steady,
			Vector3(3.0f, 3.4f, -8.5f), 0.9f, Vector3(-2.0f, -1.0f, -12.0f), Vector3(12.0f, 5.0f, -4.0f) },
		// 食堂の長いテーブルの真上
		{ u8"食堂のランタン", StageLights::Kind::Lantern, StageLights::Mood::Steady,
			Vector3(16.0f, 3.4f, -9.1f), 0.9f, Vector3(12.0f, -1.0f, -12.0f), Vector3(20.0f, 5.0f, -4.0f) },
		// 礼拝堂の祭壇の手前。出口の鍵を取りに行くと、守っている敵から丸見えになる
		{ u8"礼拝堂のランタン", StageLights::Kind::Lantern, StageLights::Mood::Steady,
			Vector3(22.5f, 3.4f, 8.0f), 0.9f, Vector3(19.0f, -1.0f, 0.0f), Vector3(26.0f, 5.0f, 10.0f) },
	};
	static_assert(sizeof(kFixtures) / sizeof(kFixtures[0]) <= SceneLighting::kMaxRoomLights,
		"Too many stage lights for SceneLighting");

	float Clamp01(float value)
	{
		return value < 0.0f ? 0.0f : (value > 1.0f ? 1.0f : value);
	}
}

// =============================================================================
// 置く
// =============================================================================

void StageLights::Build(Scene& scene, SceneLighting* lighting)
{
	m_Lighting = lighting;
	m_Fixtures.clear();
	unsigned int seed = 0x9E3779B9u;
	for (const FixtureDesc& desc : kFixtures)
	{
		Fixture fixture;
		fixture.name = desc.name;
		fixture.kind = desc.kind;
		fixture.mood = desc.mood;
		fixture.hook = desc.hook;
		fixture.size = desc.size;
		fixture.roomMin = desc.roomMin;
		fixture.roomMax = desc.roomMax;
		fixture.lightPosition = desc.hook - Vector3(0.0f, desc.size * 0.5f, 0.0f);
		fixture.level = 1.0f;
		seed = seed * 1664525u + 1013904223u;
		fixture.seed = seed | 1u;
		fixture.phase = static_cast<float>(seed % 1000u) * 0.0063f;

		// 天井から吊るすコード(当たり判定なし)。シャンデリアは重いので太め
		const float half = desc.kind == Kind::Chandelier ? 0.015f : 0.008f;
		if (desc.hook.y < kCeilingHeight - 0.01f)
		{
			AABB cord;
			cord.min = Vector3(desc.hook.x - half, desc.hook.y, desc.hook.z - half);
			cord.max = Vector3(desc.hook.x + half, kCeilingHeight, desc.hook.z + half);
			fixture.cord = scene.AddObject<BoxObject>(cord, Color(0.08f, 0.07f, 0.06f, 1.0f), lighting, nullptr);
		}

		if (desc.kind == Kind::Lantern)
		{
			fixture.prop = scene.AddObject<StaticModel>(kLanternModelPath, lighting);
			for (const char* material : { kLanternBody, kLanternGlass, kLanternFlame })
			{
				fixture.prop->SetTextureOverride(material, kLanternTexturePath);
			}
			fixture.prop->SetMaterialStyle(kLanternGlass, StaticModel::MaterialStyle::Glass, kGlassAlpha);
			fixture.prop->SetMaterialStyle(kLanternFlame, StaticModel::MaterialStyle::Emissive);
		}
		else
		{
			fixture.prop = scene.AddObject<StaticModel>(kChandelierModelPath, lighting);
			for (const char* material : { kChandelierBody, kChandelierBulb })
			{
				fixture.prop->SetTextureOverride(material, kChandelierTexturePath);
			}
			fixture.prop->SetMaterialStyle(kChandelierBulb, StaticModel::MaterialStyle::Emissive);
		}
		m_Fixtures.push_back(fixture);
	}
}

// モデルのいちばん上の真ん中が hook に来るように置き、大きさを size にそろえる。
// 光は炎・電球のメッシュの真ん中から出す
void StageLights::Setup()
{
	for (Fixture& fixture : m_Fixtures)
	{
		Vector3 low;
		Vector3 high;
		if (fixture.prop == nullptr || !fixture.prop->IsLoaded() || !fixture.prop->GetLocalBounds(low, high))
		{
			std::printf("Stage light %s: model not loaded\n", fixture.name);
			continue;
		}
		const Vector3 extent = high - low;
		const float measured = fixture.kind == Kind::Lantern ? extent.y : (std::max)(extent.x, extent.z);
		if (measured <= 0.0001f)
		{
			continue;
		}
		const float scale = fixture.size / measured;
		const Vector3 top((low.x + high.x) * 0.5f, high.y, (low.z + high.z) * 0.5f);
		const Matrix world = Matrix::CreateTranslation(-top) * Matrix::CreateScale(scale) *
			Matrix::CreateTranslation(fixture.hook);
		fixture.prop->SetWorldMatrixOverride(world);

		const char* glowMaterial = fixture.kind == Kind::Lantern ? kLanternFlame : kChandelierBulb;
		Vector3 glowLow;
		Vector3 glowHigh;
		if (fixture.prop->GetMaterialLocalBounds(glowMaterial, glowLow, glowHigh))
		{
			fixture.lightPosition = Vector3::Transform((glowLow + glowHigh) * 0.5f, world);
		}
		else
		{
			fixture.lightPosition = Vector3::Transform((low + high) * 0.5f, world);
		}
		std::printf("Stage light %s: size=(%.2f, %.2f, %.2f) scale=%.4f light=(%.2f, %.2f, %.2f)\n",
			fixture.name, extent.x, extent.y, extent.z, scale,
			fixture.lightPosition.x, fixture.lightPosition.y, fixture.lightPosition.z);
	}
}

// =============================================================================
// 揺らぎ
// =============================================================================

float StageLights::Random(Fixture& fixture)
{
	unsigned int& x = fixture.seed;
	x ^= x << 13;
	x ^= x >> 17;
	x ^= x << 5;
	return static_cast<float>(x & 0xFFFFFFu) / static_cast<float>(0x1000000);
}

// 今のフレームで向かう明るさ(0 から 1 くらい)を決める
float StageLights::NextTarget(Fixture& fixture, float deltaTime)
{
	const float flicker = m_Settings.flicker;
	fixture.time += deltaTime;
	const float t = fixture.time;

	// 炎のゆらぎ: 速さの違う sin を重ね、少しだけ乱数を混ぜる(同じ形がくり返して見えないように)
	const float wobble = 0.06f * std::sin(t * 7.1f + fixture.phase) +
		0.04f * std::sin(t * 12.7f + fixture.phase * 2.3f) +
		0.03f * (Random(fixture) - 0.5f);

	// 暗くなる出来事の途中なら、その明るさを掛ける
	float eventScale = 1.0f;
	if (fixture.eventTime > 0.0f)
	{
		fixture.eventTime -= deltaTime;
		eventScale = fixture.eventLevel;
	}
	const bool canStartEvent = fixture.eventTime <= 0.0f && fixture.stutter == 0 && flicker > 0.0f;

	switch (fixture.mood)
	{
	case Mood::Steady:
		// 1 秒に 0.15 回くらい、すきま風で少し暗くなる
		if (canStartEvent && Random(fixture) < 0.15f * flicker * deltaTime)
		{
			fixture.eventTime = 0.15f + 0.25f * Random(fixture);
			fixture.eventLevel = 0.6f + 0.2f * Random(fixture);
		}
		return (0.92f + wobble * flicker) * eventScale;

	case Mood::Dying:
		if (canStartEvent)
		{
			const float roll = Random(fixture);
			if (roll < 0.07f * flicker * deltaTime)
			{
				// 1 秒に 0.07 回: 消えてしまい、しばらくしてからまた燃え上がる
				fixture.eventTime = 1.0f + 1.5f * Random(fixture);
				fixture.eventLevel = 0.0f;
			}
			else if (roll < 0.7f * flicker * deltaTime)
			{
				// 1 秒に 0.6 回くらい: 油が足りず、ぐっと暗くなる
				fixture.eventTime = 0.08f + 0.32f * Random(fixture);
				fixture.eventLevel = 0.1f + 0.35f * Random(fixture);
			}
		}
		return (0.75f + wobble * 1.8f * flicker) * eventScale;

	case Mood::Faulty:
	default:
		// 電球はほぼ一定。ときどき接触が悪くなって、何回かチカチカする
		if (fixture.stutter > 0)
		{
			if (fixture.eventTime <= 0.0f)
			{
				--fixture.stutter;
				fixture.eventTime = 0.03f + 0.06f * Random(fixture);
				fixture.eventLevel = (fixture.stutter % 2 == 1) ? 0.15f : 1.0f;
			}
		}
		else if (canStartEvent && Random(fixture) < 0.1f * flicker * deltaTime)
		{
			// 偶数回にすると、暗い → 明るい の組で終わる
			fixture.stutter = 4 + 2 * static_cast<int>(Random(fixture) * 3.0f);
		}
		return (0.97f + 0.03f * std::sin(t * 1.3f + fixture.phase)) * eventScale;
	}
}

void StageLights::Update(float deltaTime, bool lit)
{
	if (m_Lighting == nullptr)
	{
		return;
	}
	const bool on = lit && m_Settings.enabled;
	for (int i = 0; i < static_cast<int>(m_Fixtures.size()); ++i)
	{
		Fixture& fixture = m_Fixtures[i];
		const float target = on ? (std::max)(NextTarget(fixture, deltaTime), 0.0f) : 0.0f;
		// 炎はふわっと、電球はすぐに明るさが変わる
		const float rate = fixture.kind == Kind::Lantern ? 18.0f : 60.0f;
		fixture.level += (target - fixture.level) * Clamp01(rate * deltaTime);

		const bool lantern = fixture.kind == Kind::Lantern;
		const Vector3& color = lantern ? kFlameColor : kBulbColor;
		const float intensity = lantern ? m_Settings.lanternIntensity : m_Settings.chandelierIntensity;
		const float range = lantern ? m_Settings.lanternRange : m_Settings.chandelierRange;
		m_Lighting->SetRoomLight(i, fixture.lightPosition, color * (intensity * fixture.level), range,
			fixture.roomMin, fixture.roomMax, m_Settings.fadeWidth);
		if (fixture.prop != nullptr)
		{
			fixture.prop->SetEmissiveTint(color * ((lantern ? kFlameGlow : kBulbGlow) * fixture.level));
		}
	}
}
