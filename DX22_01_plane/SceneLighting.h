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
	// 光の模様(shape: x = 芯の半径、y = 輪の位置、z = 輪の太さ、w = うすい広がり)と、
	// shape2(x = 輪の明るさ、y = ムラ、z = 光が半分に弱まる距離(m))
	void SetFlashShape(const DirectX::XMFLOAT4& shape, const DirectX::XMFLOAT4& shape2);
	DirectX::SimpleMath::Vector3 GetFlashColor() const;

	// ---- 点の光 ----
	// シェーダーの POINT_LIGHT_COUNT と同じ数。0 番は一瞬だけ光る光、残りがステージに置いた明かり
	// 0 番 = 銃口の光、1〜kMaxRoomLights 番 = ステージの明かり、最後 = 懐中電灯の跳ね返り
	static constexpr int kMaxPointLights = 13;
	static constexpr int kMaxRoomLights = kMaxPointLights - 2;
	static constexpr int kBounceSlot = kMaxPointLights - 1;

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

	// 懐中電灯の跳ね返り: 光が当たった壁の少し手前に置く、弱い点の光(部屋の箱は使わない)。
	// 敵の明るさの判定(SampleBrightness)には入るが、部屋の明るさ(SampleRoomBrightness)には入れない
	void SetBounceLight(const DirectX::SimpleMath::Vector3& position,
		const DirectX::SimpleMath::Vector3& color, float range);

	// ---- つや・露出 ----
	void SetEyePosition(const DirectX::SimpleMath::Vector3& position); // つやの計算に使うカメラの位置
	void SetSpecular(float shininess, float strength);
	void SetExposure(float exposure); // 画面の明るさに掛ける倍率(目の慣れ)

	// ---- 懐中電灯の影 ----
	// viewProjection: ライトから見たビュー × プロジェクション(影の画像を描いたときと同じもの)
	// normalOffset: 調べる点を面の外側へずらす距離(m)。ずらさないと光の当たる面に、しま模様の影が出る
	// nearPlane / farPlane: 影の画像を描いたときの手前・奥の距離(PCSS で深度を距離に戻すのに使う)
	// lightSize: ライトの大きさ(影の画像の幅 = 1)。大きいほど、物から離れた影がぼける
	// maxRadiusTexels: ぼかす半径の上限(影の画像のピクセル数)。pcss = false なら今まで通りの 3x3
	void SetFlashShadow(const DirectX::SimpleMath::Matrix& viewProjection, float normalOffset,
		float nearPlane, float farPlane, float lightSize, float maxRadiusTexels, bool pcss);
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
	// 部屋そのものの明るさ(環境光・平行光・ステージの明かりだけ)。懐中電灯と銃口の光は入れない。
	// プレイヤーがペンライトを自動で出す・しまうときに使う(自分のライトで明るくなって消える、を起こさない)
	float SampleRoomBrightness(const DirectX::SimpleMath::Vector3& position) const;

	// 懐中電灯の光が point にどれだけ届いているか(0〜1)。
	// 光の模様と、距離の 2 乗での弱まり。シェーダーの cone * rangeFactor と同じ。
	float SampleFlashCone(const DirectX::SimpleMath::Vector3& point) const;
	// 光の円錐の中に point が入っているか(0〜1)。光の模様の形だけで、距離では「届く距離で 0」までまっすぐ弱まる。
	// 敵の「ライトが目に入ってまぶしい」判定用(遠くの敵にライトを向けても気づかれるように、2 乗では弱めない)
	float SampleFlashBeam(const DirectX::SimpleMath::Vector3& point) const;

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
		// x = 届く距離、y = 外側の角度の cos、z = 内側の角度の cos、w = 外側の角度の tan
		// (シェーダーで毎回角度を計算しなくて済むように、cos にしてから送る)
		DirectX::XMFLOAT4 flashParams{ 80.0f, 0.75f, 0.93f, 0.88f };
		// 影: ワールド座標 → 影の画像の座標(転置して送る)
		DirectX::XMFLOAT4X4 flashViewProjection{};
		// x = 影を使うか(1 / 0)、y = 面の外側へずらす距離(m)、z = 影の画像の 1 ピクセルの大きさ(1 / 大きさ)
		// w = PCSS(物から離れるほど影をぼかす)を使うか(1 / 0)
		DirectX::XMFLOAT4 shadowParams{ 0.0f, 0.03f, 1.0f / 2048.0f, 0.0f };
		// 点の光: xyz = 位置、w = 届く距離。色が 0 のときは光っていない
		DirectX::XMFLOAT4 pointPosition[kMaxPointLights]{};
		DirectX::XMFLOAT4 pointColor[kMaxPointLights]{};
		// 光が届く部屋の箱。boundsMin.w = 箱を使うか(1 / 0)、boundsMax.w = 箱の外で消える幅(m)
		DirectX::XMFLOAT4 pointBoundsMin[kMaxPointLights]{};
		DirectX::XMFLOAT4 pointBoundsMax[kMaxPointLights]{};
		// 光の模様。x = 芯の半径、y = 輪の位置、z = 輪の太さ、w = うすい広がりの明るさ
		// (どれも「光の中心 = 0、外側の角度 = 1」の割合)
		DirectX::XMFLOAT4 flashShape{ 0.25f, 0.45f, 0.08f, 0.25f };
		// x = 輪の明るさ、y = ムラの強さ、z = 光が半分に弱まる距離(m)、w = 未使用
		DirectX::XMFLOAT4 flashShape2{ 0.3f, 0.05f, 2.5f, 0.0f };
		// つや: カメラの位置(xyz)と、x = つやの鋭さ、y = つやの強さ
		DirectX::XMFLOAT4 eyePosition{ 0.0f, 0.0f, 0.0f, 0.0f };
		DirectX::XMFLOAT4 specularParams{ 32.0f, 1.5f, 0.0f, 0.0f };
		// 影(PCSS): x = 手前の距離、y = 奥の距離、z = ライトの大きさ、w = ぼかす半径の上限(ピクセル)
		DirectX::XMFLOAT4 shadowParams2{ 0.1f, 30.0f, 0.005f, 16.0f };
		// x = 露出(画面の明るさに掛ける倍率)
		DirectX::XMFLOAT4 exposureParams{ 1.0f, 0.0f, 0.0f, 0.0f };
	};

	// i 番の点の光が point にどれだけ届くか(0〜1、シェーダーの PointLightReach と同じ式)
	float SamplePointReach(int index, const DirectX::SimpleMath::Vector3& point) const;
	// 光の向きから見た point の光の模様の明るさ(0〜1)。distanceToLight にライトからの距離を入れる
	float FlashShapeAt(const DirectX::SimpleMath::Vector3& point, float& distanceToLight) const;

	static_assert(sizeof(LightData) % 16 == 0,
		"Constant buffers require 16-byte alignment");

	LightData m_Data;                              // CPU 側の値(Set〜 で書き換える)
};
