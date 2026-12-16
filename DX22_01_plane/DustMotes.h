#pragma once

#include <memory>
#include <random>
#include <vector>

#include <SimpleMath.h>

#include "Renderer.h"
#include "Shader.h"
#include "VertexBuffer.h"

class Camera;
class CollisionWorld;
class SceneLighting;

// =============================================================================
// 懐中電灯の光の中に漂うほこりの粒
//
// ライトの前のランダムな所に小さな粒を置き、ゆっくり漂わせる。
// 明るさは「その粒がライトの光にどれだけ照らされているか」(SceneLighting::SampleFlashCone)で決めるので、
// 光の中だけできらきら光り、光の外へ出ると見えなくなる。
// 光の外へ出た粒・ライトから離れすぎた粒は、ライトの前へ置き直す(プレイヤーが動いても、光の中に粒がある)。
// 置くときに、ライトとの間に壁がないかを調べる(壁の向こうで粒が光らないように)。
//
// 描き方: 粒ごとにカメラの方を向いた四角(三角形 2 枚)を作り、ぼかした丸の画像を加算合成で重ねる。
// =============================================================================
class DustMotes
{
public:
	struct Settings
	{
		bool enabled = true;
		int count = 160;            // 粒の数
		float brightness = 0.25f;   // 明るさ(ライトの色の何倍で光るか)
		float sizeMin = 0.006f;     // 粒の大きさ(半径、m)
		float sizeMax = 0.016f;
		float spawnNear = 0.4f;     // ライトからこの距離〜spawnFar の間に置く(m)
		float spawnFar = 4.5f;
		float driftSpeed = 0.025f;  // 漂う速さ(m/秒)
		float fallSpeed = 0.006f;   // ゆっくり落ちる速さ(m/秒)
		float twinkle = 0.5f;       // きらめき(0 = 一定、1 = 大きく明滅する)
	};

	bool Init();
	// 粒を動かし、光の外へ出た粒を置き直す
	void Update(const SceneLighting& lighting, const CollisionWorld& collision, float deltaTime);
	// シーンを描いた後に呼ぶ(深度の判定はするので、壁の後ろの粒は隠れる)
	void Draw(Camera& camera, const SceneLighting& lighting);

	Settings& GetSettings() { return m_Settings; }

private:
	struct Mote
	{
		DirectX::SimpleMath::Vector3 position;
		DirectX::SimpleMath::Vector3 velocity;
		float phase = 0.0f; // きらめきとふらつきをずらす
		float size = 0.01f;
		bool alive = false;
	};

	// ライトの光の中のランダムな所に置く(壁の向こうになったら置かない)
	void Spawn(Mote& mote, const SceneLighting& lighting, const CollisionWorld& collision);
	float Random01() { return m_Uniform(m_Random); }

	Settings m_Settings;
	std::vector<Mote> m_Motes;
	std::vector<VERTEX_3D> m_Vertices;
	VertexBuffer<VERTEX_3D> m_VertexBuffer;
	Shader m_Shader;
	std::shared_ptr<Texture> m_Texture; // ぼかした丸
	std::mt19937 m_Random{ 12345u };
	std::uniform_real_distribution<float> m_Uniform{ 0.0f, 1.0f };
	float m_Time = 0.0f;
	bool m_Initialized = false;
};
