#include "PlayerAnimator.h"

#include <algorithm>
#include <cmath>

#include "Player.h"
#include "SkinnedModel.h"

namespace
{
	constexpr float kFadeSeconds = 0.2f;       // 普通の切り替えにかける時間
	constexpr float kCrouchFadeSeconds = 0.3f; // 立つ・しゃがむの切り替えは少しゆっくり
	constexpr float kMinRate = 0.5f;           // 再生速度の下限と上限(極端に遅い・速いと不自然)
	constexpr float kMaxRate = 2.0f;
}

void PlayerAnimator::Load(SkinnedModel& model, const std::string& folder)
{
	// 今はライトと銃の持ち分けがない仮の組み合わせ(持ち替えを作るときにモードごとに分ける)
	m_Idle = model.AddClip(folder + "Pistol Idle.fbx");
	m_Walk = model.AddClip(folder + "Pistol Walk.fbx");
	m_Run = model.AddClip(folder + "Slow Run.fbx");
	m_CrouchIdle = model.AddClip(folder + "Crouching Idle.fbx");
	m_CrouchWalk = model.AddClip(folder + "Crouched Walking.fbx");
	m_Dying = model.AddClip(folder + "Dying.fbx");

	// モデルの正面の向きを、前へ歩くアニメーションが進む向きから求める。
	// (Mixamo のモデルは -Z を向いているので、プレイヤーの向き(+Z が 0)に合わせるには 180 度回す)
	if (const AnimationClip* walk = model.GetClip(m_Walk))
	{
		const auto& forward = walk->GetRootMotionDirection();
		m_YawOffset = -std::atan2(forward.x, forward.z);
	}
	Reset(model);
}

void PlayerAnimator::Reset(SkinnedModel& model)
{
	model.SetPlaybackRate(1.0f);
	model.Play(m_Idle, 0.0f, true, true);
}

float PlayerAnimator::RateFor(const SkinnedModel& model, int clip, float speed) const
{
	const AnimationClip* animation = model.GetClip(clip);
	if (animation == nullptr || animation->GetRootMotionSpeed() <= 0.0f)
	{
		return 1.0f;
	}
	// アニメーションが 1 秒に進む距離(メートル)と、実際の速さの比
	const float animationSpeed = animation->GetRootMotionSpeed() * kModelScale;
	return std::clamp(speed / animationSpeed, kMinRate, kMaxRate);
}

void PlayerAnimator::Update(SkinnedModel& model, const Player& player, bool caught)
{
	if (!model.IsLoaded())
	{
		return;
	}

	// 捕まったら倒れる(最後の姿勢で止まる)
	if (caught && m_Dying >= 0)
	{
		model.SetPlaybackRate(1.0f);
		model.Play(m_Dying, 0.15f, false);
		return;
	}

	const float speed = player.GetHorizontalSpeed();
	int clip = m_Idle;
	float fade = kFadeSeconds;
	float rate = 1.0f;
	switch (player.GetMoveState())
	{
	case Player::MoveState::Walk:
		clip = m_Walk;
		rate = RateFor(model, clip, speed);
		break;
	case Player::MoveState::Run:
		clip = m_Run;
		rate = RateFor(model, clip, speed);
		break;
	case Player::MoveState::Crouch:
		clip = m_CrouchIdle;
		fade = kCrouchFadeSeconds;
		break;
	case Player::MoveState::CrouchWalk:
		clip = m_CrouchWalk;
		rate = RateFor(model, clip, speed);
		fade = kCrouchFadeSeconds;
		break;
	default: // Idle と Fall
		break;
	}

	if (clip < 0)
	{
		clip = m_Idle; // そのアニメーションのファイルがないときは待機で代用する
	}
	model.Play(clip, fade, true);
	model.SetPlaybackRate(rate);
}
