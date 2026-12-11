#pragma once

#include <DirectXMath.h>
#include <SimpleMath.h>

// =============================================================================
// シーンのライト
//
// 環境光・平行光・懐中電灯(スポットライト)の値を 1 つにまとめて持ち、
// 定数バッファで GPU のシェーダー(shader/modelLighting.hlsli)へ送る。
// シーンのすべてのオブジェクトが同じ 1 つのライトを共有する。
// =============================================================================
class SceneLighting
{
public:
	// 定数バッファ(GPU に送るためのメモリ)を作る
	bool Init();
	void Uninit();
	// 今の値を GPU に送り、ピクセルシェーダーの b0 にセットする。描く前に毎回呼ぶ。
	bool Bind() const;

	// 平行光(太陽や月のような、どこでも同じ向きの光)の向き・色と、環境光の明るさ
	void SetLight(
		const DirectX::SimpleMath::Vector3& direction,
		const DirectX::SimpleMath::Vector3& color,
		float ambient);
	// ---- 懐中電灯 ----
	void SetFlashPosition(const DirectX::SimpleMath::Vector3& position);
	void SetFlashDirection(const DirectX::SimpleMath::Vector3& direction);
	void SetFlashRange(float range); // 光が届く距離
	// 円錐の内側の角度まではまっすぐ明るく、外側の角度に向かってなめらかに暗くなる
	void SetFlashConeAngles(float innerDegrees, float outerDegrees);
	void SetFlashEnabled(bool enabled);
	// 光の色と強さ(SetFlashEnabled(true) の後に呼ぶと、懐中電灯の白い光の代わりにこの色になる)。
	// タイトル画面では、このスポットライトを裸電球の光として使う
	void SetFlashColor(const DirectX::SimpleMath::Vector3& color);

	// ---- 点の光 ----
	// シェーダーの POINT_LIGHT_COUNT と同じ数。0 番は一瞬だけ光る光、残りがステージに置いた明かり
	static constexpr int kMaxPointLights = 12;
	static constexpr int kMaxRoomLights = kMaxPointLights - 1;

	// 一瞬だけ光る点の光(銃口の光)。
	// position から全方向へ、range(m)まで届く光。影は付けない。color が 0 なら消えている
	void SetPointLight(const DirectX::SimpleMath::Vector3& position,
		const DirectX::SimpleMath::Vector3& color, float range);

	// ステージに置いた明かり(index は 0 から kMaxRoomLights - 1)。
	// 影は付けないので、光は roomMin〜roomMax の箱(その部屋)の中だけに届けて、壁の向こうへ漏らさない。
	// 箱の外へはみ出すと fadeWidth(m)の幅でなめらかに消える
	void SetRoomLight(int index, const DirectX::SimpleMath::Vector3& position,
		const DirectX::SimpleMath::Vector3& color, float range,
		const DirectX::SimpleMath::Vector3& roomMin, const DirectX::SimpleMath::Vector3& roomMax,
		float fadeWidth);
	void ClearRoomLights(); // ステージの明かりをすべて消す

	// ---- 懐中電灯の影 ----
	// viewProjection: ライトから見たビュー × プロジェクション(影の画像を描いたときと同じもの)
	// normalOffset: 調べる点を面の外側へずらす距離(m)。ずらさないと光の当たる面に、しま模様の影が出る
	void SetFlashShadow(const DirectX::SimpleMath::Matrix& viewProjection, float normalOffset);
	void DisableFlashShadow(); // 影の画像を描かなかったフレームは、影を調べない
	DirectX::SimpleMath::Vector3 GetFlashPosition() const;
	DirectX::SimpleMath::Vector3 GetFlashDirection() const;
	float GetFlashRange() const { return m_Data.flashParams.x; }
	float GetFlashOuterCos() const { return m_Data.flashParams.y; } // 外側の角度の cos

	// ---- CPU 側の明るさ計算(敵の知覚で使う) ----
	// シェーダー(shader/modelLighting.hlsli の GetModelBrightness)と同じ式で、
	// position がどれくらい明るいかを返す(RGB を輝度 1 つにまとめた値)。
	// 画面で暗く見える場所は、判定でもちゃんと暗くなる。
	// キャラクターの体は丸く、どこかの面は光の方を向いているので、
	// シェーダーにある「面の向き」の項は 1(真正面から当たっている)として計算する。
	// ライトを増やしたら、ここにも同じように足していく。
	float SampleBrightness(const DirectX::SimpleMath::Vector3& position) const;

	// 懐中電灯の光が point にどれだけ届いているか(0〜1)。
	// 円錐の内側ほど、ライトに近いほど 1 に近い。シェーダーの cone * rangeFactor と同じ。
	float SampleFlashCone(const DirectX::SimpleMath::Vector3& point) const;

	bool IsFlashEnabled() const;

private:
	// GPU に送るデータ。シェーダーの cbuffer LightBuffer と同じ並び・同じ大きさにすること。
	// float4(16 バイト)単位でそろえないと、GPU 側で値がずれて読まれる。
	// w(4 つ目の値)は使っていない。
	struct alignas(16) LightData
	{
		DirectX::XMFLOAT4 direction{ 1.0f, -1.0f, 0.0f, 0.0f };
		DirectX::XMFLOAT4 color{ 0.12f, 0.12f, 0.12f, 0.0f };
		DirectX::XMFLOAT4 ambient{ 0.04f, 0.04f, 0.04f, 0.0f };
		DirectX::XMFLOAT4 flashPosition{ 0.0f, 6.0f, -10.0f, 0.0f };
		DirectX::XMFLOAT4 flashDirection{ 0.0f, -0.1f, 1.0f, 0.0f };
		DirectX::XMFLOAT4 flashColor{ 2.0f, 1.9f, 1.6f, 0.0f };
		// x = 届く距離、y = 外側の角度の cos、z = 内側の角度の cos
		// (シェーダーで毎回角度を計算しなくて済むように、cos にしてから送る)
		DirectX::XMFLOAT4 flashParams{ 80.0f, 0.75f, 0.93f, 0.0f };
		// 影: ワールド座標 → 影の画像の座標(転置して送る)
		DirectX::XMFLOAT4X4 flashViewProjection{};
		// x = 影を使うか(1 / 0)、y = 面の外側へずらす距離(m)、z = 影の画像の 1 ピクセルの大きさ(1 / 大きさ)
		DirectX::XMFLOAT4 shadowParams{ 0.0f, 0.03f, 1.0f / 2048.0f, 0.0f };
		// 点の光: xyz = 位置、w = 届く距離。色が 0 のときは光っていない
		DirectX::XMFLOAT4 pointPosition[kMaxPointLights]{};
		DirectX::XMFLOAT4 pointColor[kMaxPointLights]{};
		// 光が届く部屋の箱。boundsMin.w = 箱を使うか(1 / 0)、boundsMax.w = 箱の外で消える幅(m)
		DirectX::XMFLOAT4 pointBoundsMin[kMaxPointLights]{};
		DirectX::XMFLOAT4 pointBoundsMax[kMaxPointLights]{};
	};

	// i 番の点の光が point にどれだけ届くか(0〜1、シェーダーの PointLightReach と同じ式)
	float SamplePointReach(int index, const DirectX::SimpleMath::Vector3& point) const;

	static_assert(sizeof(LightData) % 16 == 0,
		"Constant buffers require 16-byte alignment");

	LightData m_Data;                              // CPU 側の値(Set〜 で書き換える)
};
