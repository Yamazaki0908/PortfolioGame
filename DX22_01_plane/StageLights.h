#pragma once

#include <SimpleMath.h>
#include <vector>

class BoxObject;
class Scene;
class SceneLighting;
class StaticModel;

// =============================================================================
// ステージに置いた明かり(吊りランタンとシャンデリア)
//
// 館は暗いままにして、明かりは少しだけ置く。明かりの下は周りがよく見える代わりに、
// 敵の目からもプレイヤーがよく見える(SceneLighting::SampleBrightness に入るため)。
// 光は影を付けない点の光なので、部屋の箱の中だけに届けて、壁の向こうへ漏らさない。
//   - Build:  Scene::Init の前に、モデルと吊るすコードを置く
//   - Setup:  モデルを読み込んだ後に 1 回、大きさと光の出る位置を決める
//   - Update: 毎フレーム、炎の揺らぎ・電球のちらつきを進めて SceneLighting に送る
// =============================================================================
class StageLights
{
public:
	// デバッグ画面(「光と影」タブ)で調整する値
	struct Settings
	{
		bool enabled = true;
		float lanternIntensity = 1.2f;    // ランタンの明るさ
		float lanternRange = 6.0f;        // ランタンの光が届く距離(m)
		float chandelierIntensity = 1.5f; // シャンデリアの明るさ
		float chandelierRange = 9.0f;     // シャンデリアの光が届く距離(m)
		float flicker = 1.0f;             // 揺らぎ・ちらつきの強さ(0 で一定の明るさ)
		float fadeWidth = 0.2f;           // 部屋の箱の外で光が消える幅(m)。壁の厚さ(0.4)の半分までにする
	};

	enum class Kind
	{
		Lantern,    // 吊りランタン(炎)
		Chandelier, // シャンデリア(電球)
	};
	enum class Mood
	{
		Steady, // 落ち着いた炎。ときどき風で少し暗くなる
		Dying,  // 消えかけの炎。よく暗くなり、ときどき数秒消える
		Faulty, // 接触の悪い電球。ふだんは一定で、ときどきチカチカする
	};

	void Build(Scene& scene, SceneLighting* lighting);
	void Setup();
	// lit = false のときは全部消す
	void Update(float deltaTime, bool lit);

	Settings& GetSettings() { return m_Settings; }

private:
	struct Fixture
	{
		const char* name = "";
		Kind kind = Kind::Lantern;
		Mood mood = Mood::Steady;
		DirectX::SimpleMath::Vector3 hook;    // モデルのいちばん上(吊るす所)の位置
		float size = 1.0f;                    // ランタンは高さ、シャンデリアは横幅(m)
		DirectX::SimpleMath::Vector3 roomMin; // 光が届く部屋の箱
		DirectX::SimpleMath::Vector3 roomMax;
		StaticModel* prop = nullptr;
		BoxObject* cord = nullptr;
		DirectX::SimpleMath::Vector3 lightPosition; // 光の出る位置(炎・電球の真ん中)

		// 明るさの揺らぎ(level = 今の明るさ、target = 向かう明るさ)
		float level = 0.0f;
		float time = 0.0f;
		float phase = 0.0f;
		float eventTime = 0.0f;  // 暗くなる・消える出来事の残り時間(秒)
		float eventLevel = 1.0f; // その間の明るさの倍率
		int stutter = 0;         // 電球のチカチカの残り回数
		unsigned int seed = 1;
	};

	float Random(Fixture& fixture); // 0 から 1 の乱数(明かりごとに別の並び)
	float NextTarget(Fixture& fixture, float deltaTime);

	Settings m_Settings;
	std::vector<Fixture> m_Fixtures;
	SceneLighting* m_Lighting = nullptr;
};
