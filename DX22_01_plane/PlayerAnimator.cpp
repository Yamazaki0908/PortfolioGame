#include "PlayerAnimator.h"

#include <Windows.h>

#include <algorithm>
#include <cmath>

#include "Player.h"
#include "SkinnedModel.h"

using DirectX::SimpleMath::Matrix;
using DirectX::SimpleMath::Quaternion;
using DirectX::SimpleMath::Vector3;

namespace
{
	constexpr float kFadeSeconds = 0.2f;       // 普通の切り替えにかける時間
	constexpr float kCrouchFadeSeconds = 0.3f; // 立つ・しゃがむの切り替えは少しゆっくり
	constexpr float kMinRate = 0.5f;           // 再生速度の下限と上限(極端に遅い・速いと不自然)
	constexpr float kMaxRate = 2.0f;

	float SmoothFactor(float rate, float deltaTime)
	{
		return 1.0f - std::exp(-rate * deltaTime);
	}

	PlayerAnimator::ArmPose LerpArm(const PlayerAnimator::ArmPose& a, const PlayerAnimator::ArmPose& b, float t)
	{
		PlayerAnimator::ArmPose result;
		result.hand = Vector3::Lerp(a.hand, b.hand, t);
		result.pole = Vector3::Lerp(a.pole, b.pole, t);
		result.aim = Vector3::Lerp(a.aim, b.aim, t);
		result.itemOffset = Vector3::Lerp(a.itemOffset, b.itemOffset, t);
		return result;
	}
}

void PlayerAnimator::Load(SkinnedModel& model, const std::string& folder)
{
	// 体全体の動きは、何も持たない普通のアニメーション(手に持つものは右腕の IK で表す)。
	// ファイルがなければ、銃を構えたアニメーションで代用する。
	m_Idle = model.AddClip(folder + "Idle.fbx");
	if (m_Idle < 0) { m_Idle = model.AddClip(folder + "Pistol Idle.fbx"); }
	m_Walk = model.AddClip(folder + "Walking.fbx");
	if (m_Walk < 0) { m_Walk = model.AddClip(folder + "Pistol Walk.fbx"); }
	m_Run = model.AddClip(folder + "Slow Run.fbx");
	m_CrouchIdle = model.AddClip(folder + "Crouching Idle.fbx");
	m_CrouchWalk = model.AddClip(folder + "Crouched Walking.fbx");
	m_Dying = model.AddClip(folder + "Dying.fbx");

	// モデルの正面の向きを、前へ歩くアニメーションが進む向きから求める。
	// (Mixamo のモデルは -Z を向いているので、プレイヤーの向き(+Z が 0)に合わせるには 180 度回す)
	if (const AnimationClip* walk = model.GetClip(m_Walk))
	{
		m_ModelForward = walk->GetRootMotionDirection();
		m_YawOffset = -std::atan2(m_ModelForward.x, m_ModelForward.z);
	}
	// 右 = 上 × 前(DirectX の左手座標系)
	m_ModelRight = Vector3(0.0f, 1.0f, 0.0f).Cross(m_ModelForward);
	m_ModelRight.Normalize();

	const Skeleton& skeleton = model.GetSkeleton();
	m_Shoulder = skeleton.FindNode("mixamorig:RightArm");
	m_Elbow = skeleton.FindNode("mixamorig:RightForeArm");
	m_Hand = skeleton.FindNode("mixamorig:RightHand");

	// 握る形のお手本(銃を握って構えているアニメーション)
	LoadGrip(model, folder + "Pistol Idle.fbx");
}

void PlayerAnimator::LoadGrip(SkinnedModel& model, const std::string& path)
{
	m_HasGrip = false;
	m_FingerNodes.clear();
	m_FingerRotations.clear();
	if (m_Hand < 0)
	{
		return;
	}

	// ---- 1. お手本のアニメーションの最初の姿勢を作る ----
	const Skeleton& skeleton = model.GetSkeleton();
	AnimationClip clip;
	std::string log;
	if (!clip.LoadFromFile(path, skeleton, "mixamorig:Hips", &log))
	{
		OutputDebugStringA(("PlayerAnimator: grip reference not loaded: " + path + "\n").c_str());
		return;
	}
	Pose pose;
	skeleton.GetBindPose(pose);
	clip.Sample(0.0f, pose);
	std::vector<Matrix> globals;
	skeleton.ComputeGlobals(pose, globals);

	// ---- 2. 指の骨(手首より先にある骨すべて)の回転を覚える ----
	//         握っている物の中心 = 親指以外の指の関節の平均(指が物をぐるっと囲んでいるので、その真ん中)
	const std::vector<Skeleton::Node>& nodes = skeleton.GetNodes();
	Vector3 gripCenter(0.0f, 0.0f, 0.0f);
	int gripPoints = 0;
	for (int node = 0; node < static_cast<int>(nodes.size()); ++node)
	{
		bool underHand = false;
		for (int parent = nodes[node].parent; parent >= 0; parent = nodes[parent].parent)
		{
			if (parent == m_Hand)
			{
				underHand = true;
				break;
			}
		}
		if (!underHand)
		{
			continue;
		}
		m_FingerNodes.push_back(node);
		m_FingerRotations.push_back(pose[node].rotation);
		if (nodes[node].name.find("Thumb") == std::string::npos)
		{
			gripCenter += globals[node].Translation();
			++gripPoints;
		}
	}
	if (gripPoints == 0)
	{
		return;
	}
	gripCenter /= static_cast<float>(gripPoints);

	// ---- 3. 握りこぶしの穴の向き = 小指の付け根 → 人差し指の付け根(指が並んでいる向き)----
	const int index = skeleton.FindNode("mixamorig:RightHandIndex1");
	const int pinky = skeleton.FindNode("mixamorig:RightHandPinky1");
	if (index < 0 || pinky < 0)
	{
		return;
	}
	m_ReferenceFistAxis = globals[index].Translation() - globals[pinky].Translation();
	m_ReferenceFistAxis.Normalize();
	m_ReferenceHand = globals[m_Hand];
	m_ReferenceGrip = gripCenter;

	// ---- 4. 銃の握り方 ----
	// Pistol Idle は銃をまっすぐ前へ向けているので、銃口 = キャラクターの正面、銃の上 = 真上とする。
	m_GunGrip = MakeGrip(m_ModelForward, Vector3(0.0f, 1.0f, 0.0f));
	m_HasGrip = true;
}

PlayerAnimator::GripFrame PlayerAnimator::MakeGrip(Vector3 forward, Vector3 up) const
{
	// 正面・上・右が直角になるように直す(右 = 上 × 正面。ItemRotation と同じ並び)
	forward.Normalize();
	up -= forward * up.Dot(forward);
	up.Normalize();
	Vector3 right = up.Cross(forward);
	right.Normalize();
	const Matrix itemInModel(
		right.x, right.y, right.z, 0.0f,
		up.x, up.y, up.z, 0.0f,
		forward.x, forward.y, forward.z, 0.0f,
		m_ReferenceGrip.x, m_ReferenceGrip.y, m_ReferenceGrip.z, 1.0f);
	// 小物 = 手首から見た小物 × 手首  →  手首から見た小物 = 小物 × 手首の逆行列
	const Matrix itemInHand = itemInModel * m_ReferenceHand.Invert();
	GripFrame grip;
	Vector3 scale;
	Matrix(itemInHand).Decompose(scale, grip.rotation, grip.position);
	return grip;
}

PlayerAnimator::GripFrame PlayerAnimator::MakeFlashlightGrip() const
{
	// 光の向き = 握りこぶしの穴の向き。手首から先が下を向く形(上 = 手首から先の反対)を基準にして、
	// ライトの軸のまわりに flashlightRoll だけ回す(ライトは丸いので、回しても見た目は変わらない)
	const Vector3 handDown = -m_ModelForward; // お手本の手は正面を指しているので、その反対
	const Matrix roll = Matrix::CreateFromAxisAngle(m_ReferenceFistAxis,
		m_Settings.flashlightRoll * (3.14159265f / 180.0f));
	return MakeGrip(m_ReferenceFistAxis, Vector3::TransformNormal(handDown, roll));
}

Matrix PlayerAnimator::ItemRotation(const Vector3& aim) const
{
	// 正面 = aim、上 = 正面とキャラクターの右に直角な向き、右 = 上 × 正面(3 本が直角になるように)
	Vector3 forward = ToModel(aim);
	forward.Normalize();
	Vector3 up = forward.Cross(m_ModelRight);
	up.Normalize();
	Vector3 right = up.Cross(forward);
	right.Normalize();
	// 行ベクトルの座標: 1 行目 = 右、2 行目 = 上、3 行目 = 正面
	return Matrix(
		right.x, right.y, right.z, 0.0f,
		up.x, up.y, up.z, 0.0f,
		forward.x, forward.y, forward.z, 0.0f,
		0.0f, 0.0f, 0.0f, 1.0f);
}

void PlayerAnimator::Reset(SkinnedModel& model, const Player& player)
{
	model.SetPlaybackRate(1.0f);
	model.Play(m_Idle, 0.0f, true, true);
	const bool gun = player.GetEquipment() == Player::Equipment::Gun;
	m_CurrentArm = gun ? m_Settings.gun : m_Settings.flashlight;
	m_GunWeight = gun ? 1.0f : 0.0f;
	m_ArmInitialized = true;
}

Vector3 PlayerAnimator::ToModel(const Vector3& character) const
{
	return m_ModelRight * character.x + Vector3(0.0f, character.y, 0.0f) + m_ModelForward * character.z;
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

void PlayerAnimator::ApplyArm(SkinnedModel& model, const Player& player, bool caught, float deltaTime)
{
	if (!model.IsLoaded() || m_Shoulder < 0 || m_Elbow < 0 || m_Hand < 0)
	{
		return;
	}

	// ---- 腕の形: 持っているものの形へ、少しずつ近づける(持ち替えのとき腕が動いて見える)----
	const bool holdingGun = player.GetEquipment() == Player::Equipment::Gun;
	const ArmPose& wanted = holdingGun ? m_Settings.gun : m_Settings.flashlight;
	if (!m_ArmInitialized)
	{
		m_CurrentArm = wanted;
		m_GunWeight = holdingGun ? 1.0f : 0.0f;
		m_ArmInitialized = true;
	}
	const float blend = SmoothFactor(m_Settings.armBlendRate, deltaTime);
	m_CurrentArm = LerpArm(m_CurrentArm, wanted, blend);
	m_GunWeight += ((holdingGun ? 1.0f : 0.0f) - m_GunWeight) * blend;

	const bool grip = m_HasGrip && m_Settings.grip;
	if (grip)
	{
		// 今の握り方 = ライトの握り方と銃の握り方を、腕の形と同じ速さで混ぜたもの
		const GripFrame light = MakeFlashlightGrip();
		const Quaternion rotation = Quaternion::Slerp(light.rotation, m_GunGrip.rotation, m_GunWeight);
		m_ItemInHand = Matrix::CreateFromQuaternion(rotation);
		m_ItemInHand.Translation(Vector3::Lerp(light.position, m_GunGrip.position, m_GunWeight));
		// 逆向き(小物から見た手首)の回転だけ。小物の向きから手首の向きを求めるときに使う
		m_HandInItemRotation = m_ItemInHand.Invert();
		m_HandInItemRotation.Translation(Vector3(0.0f, 0.0f, 0.0f));
	}
	const Matrix itemRotation = ItemRotation(m_CurrentArm.aim);

	// ---- 右腕の IK と手首の向き(倒れるアニメーションのときは使わない)----
	if (!caught)
	{
		// 1. 手首の位置を IK で決める
		const Matrix* shoulder = model.GetNodeGlobal(m_Shoulder);
		if (shoulder != nullptr)
		{
			const Vector3 target = shoulder->Translation() + ToModel(m_CurrentArm.hand);
			model.ApplyTwoBoneIK(m_Shoulder, m_Elbow, m_Hand, target, ToModel(m_CurrentArm.pole));
		}
		// 2. 手首の向き = 小物から見た手首の向き × 小物の向き
		//    (お手本で「物をこう握っていた」手の向きを、今の小物の向きに合わせて回したもの)
		if (grip)
		{
			model.OrientBone(m_Elbow, m_Hand, m_HandInItemRotation * itemRotation, m_Settings.forearmTwistShare);
		}
	}

	// 3. 指をお手本の形にする(倒れるときも、物を握ったまま)
	if (grip)
	{
		for (std::size_t i = 0; i < m_FingerNodes.size(); ++i)
		{
			model.SetLocalRotation(m_FingerNodes[i], m_FingerRotations[i]);
		}
	}
	model.RefreshBones();

	// ---- 手に持つ小物の座標 ----
	const Matrix* hand = model.GetNodeGlobal(m_Hand);
	if (hand == nullptr)
	{
		return;
	}
	// 微調整のずれ(小物の右・上・前)。行ベクトルなので、先に掛けると小物の向きで動く
	const Matrix offset = Matrix::CreateTranslation(m_CurrentArm.itemOffset);
	if (grip)
	{
		// 小物は手に固定: 小物 = ずれ × 手首から見た小物 × 手首
		m_ItemFrame = offset * m_ItemInHand * (*hand);
	}
	else
	{
		// お手本がないとき: 向きは aim のまま、位置は手首
		Matrix frame = itemRotation;
		frame.Translation(hand->Translation());
		m_ItemFrame = offset * frame;
	}
}
