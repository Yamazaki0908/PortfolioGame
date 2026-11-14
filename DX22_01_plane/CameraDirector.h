#pragma once

#include <SimpleMath.h>

class Camera;
class Stage;

// =============================================================================
// 部屋ごとの固定カメラ(カメラワーク)
//
// プレイヤーがいる部屋の CameraShot を選び、そのカメラにパッと切り替える(カット)。
//
// 「入力の引き継ぎ」:
//   固定カメラのゲームでは、カメラが切り替わると「奥」の向きが変わるので、
//   W を押し続けているのに急に横へ曲がってしまう(操作が暴れる)。
//   そこで、切り替わった瞬間の「前方向」を覚えておき、プレイヤーが移動の入力を
//   いったん離すまでは古い前方向のまま動かす。離したら新しいカメラの向きに合わせる。
// =============================================================================
class CameraDirector
{
public:
	// 最初の状態に戻す(次の Update で、いる部屋のカメラにすぐ合わせる)
	void Reset();

	// プレイヤーの位置からカメラを選び、位置と見る点を決める。
	// カメラが切り替わった(カットした)フレームは true を返す。
	bool Update(const Stage& stage, const DirectX::SimpleMath::Vector3& playerPosition);

	// 決めた位置と見る点をカメラに設定する
	void Apply(Camera& camera) const;

	// プレイヤーに渡す移動の前方向(水平、長さ 1)。
	// hasMoveInput: プレイヤーが今、移動の入力をしているか
	DirectX::SimpleMath::Vector3 UpdateMoveBasis(bool hasMoveInput);

	int GetShotIndex() const { return m_Shot; }
	bool IsBasisHeld() const { return m_BasisHeld; }
	int GetCutCount() const { return m_CutCount; }

private:
	DirectX::SimpleMath::Vector3 GetCameraForward() const;

	int m_Shot = -1; // 今のカメラの番号(-1 = まだ決まっていない)
	DirectX::SimpleMath::Vector3 m_Eye{ 0.0f, 5.0f, -10.0f };
	DirectX::SimpleMath::Vector3 m_Target{ 0.0f, 0.0f, 0.0f };

	DirectX::SimpleMath::Vector3 m_MoveBasis{ 0.0f, 0.0f, 1.0f }; // プレイヤーに渡している前方向
	bool m_BasisHeld = false; // 切り替え前の前方向を使い続けているか
	int m_CutCount = 0;       // 切り替えた回数(デバッグ表示用)
};
