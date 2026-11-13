#pragma once

#include <string>

class Player;
class SkinnedModel;

// =============================================================================
// プレイヤーのアニメーションの切り替え
//
// プレイヤーの動きの状態(待機・歩き・走り・しゃがみ・しゃがみ歩き)に合わせて、
// SkinnedModel で再生するアニメーションを選ぶ。
//   - 切り替えるときは少しの時間をかけて混ぜる(パッと変わらない)
//   - 歩き・走りは、実際の移動の速さに合わせて再生速度を変える
//     (アニメーションの 1 周で進む距離と移動の速さが合わないと、足が床を滑って見える)
//   - 捕まったら倒れるアニメーション(繰り返さない)
//
// ※ 今はライトと銃の持ち分けがない仮の組み合わせ。持ち替えを作るときに、
//   モードごとにアニメーションを分ける。
// =============================================================================
class PlayerAnimator
{
public:
	// folder の中のアニメーションのファイルを読み込む。モデルの読み込み(Init)の後に呼ぶ。
	void Load(SkinnedModel& model, const std::string& folder);
	// 最初の状態(待機)に戻す
	void Reset(SkinnedModel& model);
	// 毎フレーム: プレイヤーの状態からアニメーションを選ぶ。caught = 敵に捕まった
	void Update(SkinnedModel& model, const Player& player, bool caught);

	// モデルの正面とプレイヤーの向きのずれ(ラジアン)。プレイヤーの向きにこれを足して回す。
	float GetModelYawOffset() const { return m_YawOffset; }

	// 読み込んだモデルを何倍して表示しているか(Mixamo はセンチメートルなので 0.01)。
	// アニメーションの進む速さ(モデルの単位 / 秒)をメートル / 秒に直すのに使う。
	static constexpr float kModelScale = 0.01f;

private:
	float RateFor(const SkinnedModel& model, int clip, float speed) const;

	int m_Idle = -1;
	int m_Walk = -1;
	int m_Run = -1;
	int m_CrouchIdle = -1;
	int m_CrouchWalk = -1;
	int m_Dying = -1;
	float m_YawOffset = 0.0f;
};
