#pragma once

#include <SimpleMath.h>

class CollisionWorld;
class Player;
class SceneLighting;

// =============================================================================
// 敵の知覚(視界 + 明るさ)
//
// 敵の目から見て、プレイヤーが「どれだけ見えやすいか」を 0〜1 の数値(score)で出す。
// 「見えた / 見えない」の 2 択にしないのがポイント。
//   - 暗がりでチラッと見えた   → score が小さい → 警戒度が少し上がるだけ
//   - 明るい場所でじっと見られた → score が大きい → 警戒度が一気に上がって追われる
// という差が、しきい値を細かく作り込まなくても自然に生まれる。
//
// ここは「判定するだけ」で、敵の状態は変えない。結果を見て警戒度や状態遷移を
// 動かすのは Enemy 側(Enemy.cpp)の役目。役割を分けておくと単体でテストしやすい。
// =============================================================================
namespace EnemyPerception
{
	// 調整用の数値。ImGui の Enemy ウィンドウから変えられる。
	struct Settings
	{
		float viewDistance = 12.0f;     // 十分明るいときにプレイヤーが見える最大距離
		float viewHalfAngleDeg = 50.0f; // 視界コーンの半分の角度(正面から左右それぞれ)
		float nearSenseDistance = 1.8f; // この距離以内なら、真横や後ろでも気配で気づく

		// --- 明るさ ---
		float fullBrightness = 0.6f;    // この明るさ以上を「十分明るい」とみなす
		float darkViewScale = 0.4f;     // 真っ暗なとき、見える距離を viewDistance の何倍にするか
		float darkVisibility = 0.25f;   // 真っ暗なときの見えやすさの下限(0 にすると簡単すぎる)

		// --- 懐中電灯 ---
		// 点けている懐中電灯は、それ自体が目立つ。光源が敵から見えていれば明るさに足す。
		float beaconBrightness = 0.35f;
		// 敵が光の正面にいる(照らされている)ときにさらに足す明るさ。
		float beaconInBeamBrightness = 0.65f;
		// 体は隠れていても、光だけが見えたときの score。調べに来るきっかけになる。
		float lightGlimpseScore = 0.35f;

		// --- プレイヤーの動き方 ---
		float crouchFactor = 0.6f;      // しゃがんでいると見つかりにくい
		float idleFactor = 0.7f;        // 止まっていると見つかりにくい
		float runFactor = 1.3f;         // 走っていると見つかりやすい
	};

	// 遮蔽チェックに使う、プレイヤーの体の点の数(頭・胸・ひざ)
	constexpr int kBodyPointCount = 3;

	// 1 フレーム分の判定結果。デバッグ表示にもそのまま使う。
	struct SightResult
	{
		float distance = 0.0f;          // 敵の目からプレイヤーの胸までの距離
		float angleDeg = 0.0f;          // 敵の正面から見たプレイヤーの角度(水平)
		bool inCone = false;            // 視界コーンの角度の内側か
		bool inNearSense = false;       // 気配で気づく距離の内側か

		// 体の各点が見えているか(壁や箱でさえぎられていないか)
		DirectX::SimpleMath::Vector3 bodyPoints[kBodyPointCount];
		bool bodyPointVisible[kBodyPointCount] = {};
		float visibleFraction = 0.0f;   // 見えている点の割合(0, 1/3, 2/3, 1)

		float sceneBrightness = 0.0f;   // ライトによるプレイヤー位置の明るさ(シェーダーと同じ式)
		bool flashlightVisible = false; // 懐中電灯の光源が敵から見えているか
		float brightness = 0.0f;        // 上の 2 つを合わせて 0〜1 にしたもの
		float effectiveViewDistance = 0.0f; // 今の明るさで実際に見える距離

		bool bodySeen = false;          // プレイヤーの体が見えた
		bool lightGlimpse = false;      // 体は見えないが、懐中電灯の光だけ見えた
		float score = 0.0f;             // 最終的な見えやすさ(0〜1)
		DirectX::SimpleMath::Vector3 seenPosition{ 0.0f, 0.0f, 0.0f }; // 何かが見えた場所(足元の高さ)
	};

	// 敵の目の位置 eye と向き facing(水平・正規化済み)から、プレイヤーの見えやすさを出す。
	// lighting が null のときは真っ暗として扱う。
	SightResult Evaluate(
		const Settings& settings,
		const CollisionWorld& world,
		const SceneLighting* lighting,
		const Player& player,
		const DirectX::SimpleMath::Vector3& eye,
		const DirectX::SimpleMath::Vector3& facing);
}
