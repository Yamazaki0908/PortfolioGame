#pragma once

#include <SimpleMath.h>

#include "Renderer.h"

class Camera;
class SceneLighting;

// =============================================================================
// 懐中電灯の光の筋(ボリュームライト)
//
// 部屋やキャラクターを描き終えた後に呼ぶ。画面全体に三角形を 1 枚描き、
// ピクセルシェーダー(shader/volumetricLightPS.hlsl)が、カメラから壁までの線の上で
// 懐中電灯の光がどれだけ空気に当たっているかを足し合わせて、画面に加算する。
//
//   1. 深度バッファを「読む用」に切り替える(Renderer::BeginDepthRead)
//   2. 光の設定(b1)とライト(b0)をセットし、深度バッファを t0 にして描く
//   3. 深度バッファを「書き込み用」に戻す(Renderer::EndDepthRead)
// =============================================================================
class VolumetricLight
{
public:
	struct Settings
	{
		bool enabled = true;
		// 値は、横から見たときに筋がはっきり見え、肩越しに見たとき照らした壁が白く飛ばないところに合わせた
		float density = 0.6f;        // 空気の濃さ(ほこりの多さ)。上げると筋がはっきりし、部屋がもやっとする
		float intensity = 0.5f;      // 筋の明るさ(いちばん明るい所で、ライトの色の何倍まで足すか)
		float forwardScatter = 0.4f; // 前方散乱(0 = どこから見ても同じ、1 に近いほどライトの方を見たときだけ明るい)
		float beamSharpness = 5.0f;  // 円すいのふちの絞り(大きいほど細い芯だけが筋に見える)
		float falloffDistance = 10.0f; // この距離くらいで光が半分に弱まる(ライトの近くほど明るい)
		float maxDistance = 22.0f;   // カメラからこの距離まで調べる(ここに近づくほど筋が消える)
		int steps = 32;              // 1 ピクセルで調べる点の数(多いほどきれいで重い。24 と 48 で見た目はほぼ同じ)
	};

	bool Init();
	// camera の位置・ビュー行列・プロジェクション行列から、画面の点をワールド座標に戻す
	void Draw(Camera& camera, const SceneLighting& lighting);

	Settings& GetSettings() { return m_Settings; }

private:
	// シェーダーの cbuffer VolumetricBuffer と同じ並び(16 バイト単位)
	struct alignas(16) Constants
	{
		DirectX::SimpleMath::Matrix invViewProjection;
		DirectX::XMFLOAT4 cameraPosition;
		DirectX::XMFLOAT4 params;  // x = 空気の濃さ、y = 強さ、z = 前方散乱、w = 歩数
		DirectX::XMFLOAT4 params2; // x = 調べる最大の距離、y = 弱まる距離、z = 円すいの絞り
	};

	Settings m_Settings;
	VertexShader m_VertexShader;
	PixelShader m_PixelShader;
};
