#pragma once

#include <SimpleMath.h>

class Camera;
class Scene;
class SceneLighting;

// =============================================================================
// 懐中電灯の影(シャドウマップ)
//
// 毎フレーム、部屋を描く前に呼ぶ。
//   1. 懐中電灯の位置から、光の向きを見る「ライトのカメラ」の行列を作る
//      (視野角 = 光の円すいの広さ。光が届く所だけを写す)
//   2. Renderer を「影の画像に描く」状態にして、シーンをそのまま描く。
//      各オブジェクトはいつも通り Draw するだけで、ライトから見た深度が影の画像に残る
//   3. ライトのカメラの行列を SceneLighting に渡す。シェーダーは各点をこの行列で
//      影の画像の座標に直し、「ライトに一番近い物」より奥にあれば影にする
// =============================================================================
class FlashlightShadow
{
public:
	struct Settings
	{
		bool enabled = true;
		float nearPlane = 0.1f;    // ライトのすぐ前(手やライト自身)は影を作らない
		float farPlane = 30.0f;    // ここより遠くは影を調べない(近い所の影を細かくするため、光の届く距離より短く)
		float fovMarginDeg = 6.0f; // 光の円すいより少し広く写す(ふちで影が切れないように)
		float normalOffset = 0.03f; // 調べる点を面の外側へずらす距離(m)。しま模様の影が出たら大きくする
		// PCSS: 物に近い影はくっきり、物から離れるほどぼける(本物の影と同じ)。オフなら 3x3 で一様にぼかす
		bool pcss = true;
		float lightSize = 0.006f;      // ライトの大きさ(影の画像の幅 = 1)。大きいほど、離れた影が大きくぼける
		float maxRadiusTexels = 16.0f; // ぼかす半径の上限(影の画像のピクセル数)
	};

	void Render(Scene& scene, Camera& camera, SceneLighting& lighting);

	Settings& GetSettings() { return m_Settings; }

private:
	Settings m_Settings;
};
