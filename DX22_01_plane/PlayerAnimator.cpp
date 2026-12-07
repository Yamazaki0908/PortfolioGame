#include "PlayerAnimator.h"

#include <Windows.h>

#include <algorithm>
#include <cmath>
#include <cstdio>

#include "Player.h"
#include "SkinnedModel.h"

using DirectX::SimpleMath::Matrix;
using DirectX::SimpleMath::Quaternion;
using DirectX::SimpleMath::Vector3;

namespace
{
	constexpr float kFadeSeconds = 0.2f;       // 普通の切り替えにかける時間
	constexpr float kCrouchFadeSeconds = 0.3f; // 立つ・しゃがむの切り替えは少しゆっくり
	constexpr float kTurnFadeSeconds = 0.15f;      // その場の旋回へ切り替える時間
	constexpr float kQuickTurnFadeSeconds = 0.08f; // クイックターンはすぐに振り向き始める
	constexpr float kMinRate = 0.5f;           // 再生速度の下限と上限(極端に遅い・速いと不自然)
	constexpr float kMaxRate = 2.0f;

	float SmoothFactor(float rate, float deltaTime)
	{
		return 1.0f - std::exp(-rate * deltaTime);
	}

	constexpr float kDegToRad = 3.14159265f / 180.0f;
	constexpr int kAimBlendId = 1; // 構えたまま歩くときの混ぜ方の番号(SkinnedModel::PlayBlend)

	float WrapAngle(float angle)
	{
		constexpr float kPi = 3.14159265f;
		while (angle > kPi) { angle -= 2.0f * kPi; }
		while (angle < -kPi) { angle += 2.0f * kPi; }
		return angle;
	}

	// キャラクターから見た向き(x = 右、y = 上、z = 前)の、左右の角度(+ = 右)と上下の角度(+ = 上)
	void YawPitchOf(Vector3 v, float& yaw, float& pitch)
	{
		v.Normalize();
		yaw = std::atan2(v.x, v.z);
		pitch = std::asin(std::clamp(v.y, -1.0f, 1.0f));
	}

	// 向き (yaw0, pitch0) を (yaw1, pitch1) へ移す、ひとつの回転(キャラクターから見た向き、行ベクトル用)。
	//   1. 左右に -yaw0 回して、いつもの向きを真正面にそろえる
	//   2. 右を軸にして、上下に pitch1 - pitch0 だけ起こす
	//   3. 左右に yaw1 回す
	// 腕の形(手首の位置・ひじ・小物の上)を全部この 1 つの回転で回すので、形が崩れない。
	// (角度を別々に足すやり方だと、手首の位置だけ違う量で動き、腕が伸び縮みしたりねじれたりする)
	Matrix AimRotation(float yaw0, float pitch0, float yaw1, float pitch1)
	{
		// CreateRotationY(a): 前 → 右へ a。CreateRotationX(-a): 前 → 上へ a
		return Matrix::CreateRotationY(-yaw0) * Matrix::CreateRotationX(-(pitch1 - pitch0)) * Matrix::CreateRotationY(yaw1);
	}

	PlayerAnimator::ArmPose LerpArm(const PlayerAnimator::ArmPose& a, const PlayerAnimator::ArmPose& b, float t)
	{
		PlayerAnimator::ArmPose result;
		result.hand = Vector3::Lerp(a.hand, b.hand, t);
		result.pole = Vector3::Lerp(a.pole, b.pole, t);
		result.aim = Vector3::Lerp(a.aim, b.aim, t);
		result.itemOffset = Vector3::Lerp(a.itemOffset, b.itemOffset, t);
		result.up = Vector3::Lerp(a.up, b.up, t);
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
	// その場で向きを変えるアニメーション(腰の回転は取り除き、プレイヤーの向きの方を回す)
	m_TurnLeft = model.AddTurnClip(folder + "Left Turn.fbx");
	m_TurnRight = model.AddTurnClip(folder + "Right Turn.fbx");
	m_QuickTurn = model.AddTurnClip(folder + "Running Turn 180.fbx");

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

	// 銃を構えたまま立つ・歩くアニメーション。歩きは、取り除いた移動の向きから
	// 「どちらへ進むアニメーションか」を決める(左右の横歩きのファイル名に頼らない)
	m_AimIdle = model.AddClip(folder + "Pistol Idle.fbx");
	m_AimWalks.clear();
	for (const char* name : { "Pistol Walk.fbx", "Pistol Walk Backward.fbx", "Pistol Strafe.fbx", "Pistol Strafe (1).fbx" })
	{
		const int clip = model.AddClip(folder + name);
		const AnimationClip* animation = model.GetClip(clip);
		if (animation == nullptr || animation->GetRootMotionSpeed() <= 1.0f)
		{
			continue; // 読めない、またはその場で足踏みするだけのアニメーションは使わない
		}
		const Vector3& travel = animation->GetRootMotionDirection();
		AimWalk walk;
		walk.clip = clip;
		walk.direction = DirectX::SimpleMath::Vector2(travel.Dot(m_ModelRight), travel.Dot(m_ModelForward));
		walk.direction.Normalize();
		m_AimWalks.push_back(walk);
		char line[256];
		std::snprintf(line, sizeof(line), "  aim walk: %s goes right %.2f, forward %.2f\n", name, walk.direction.x, walk.direction.y);
		OutputDebugStringA(line);
		std::fputs(line, stdout);
	}

	const Skeleton& skeleton = model.GetSkeleton();
	m_Shoulder = skeleton.FindNode("mixamorig:RightArm");
	m_Elbow = skeleton.FindNode("mixamorig:RightForeArm");
	m_Hand = skeleton.FindNode("mixamorig:RightHand");
	auto findNodes = [&skeleton](std::initializer_list<const char*> names)
	{
		std::vector<int> found;
		for (const char* name : names)
		{
			const int node = skeleton.FindNode(name);
			if (node >= 0)
			{
				found.push_back(node);
			}
		}
		return found;
	};
	m_SpineNodes = findNodes({ "mixamorig:Spine", "mixamorig:Spine1", "mixamorig:Spine2" });
	m_HeadNodes = findNodes({ "mixamorig:Neck", "mixamorig:Head" });
	// 足音: 足首の骨が床に着いた瞬間を調べる
	m_FootNodes[0] = skeleton.FindNode("mixamorig:LeftFoot");
	m_FootNodes[1] = skeleton.FindNode("mixamorig:RightFoot");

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

// =============================================================================
// ライトをカメラの見ている所へ向ける
//
//   1. 照らしたい点(ワールド)を、モデルのワールド行列の逆行列でモデル空間に直す
//   2. ライトのあたり(肩 + いつもの手首の位置)から、その点への向きを求め、
//      キャラクターから見た左右の角度(yaw)と上下の角度(pitch)にする
//   3. 腕が後ろに回らないよう、角度を決めた範囲に収める
//   4. 角度の一部は上半身のひねりで受け持つ(TwistSpine。肩ごと少しそちらを向く)
//   5. いつもの向き(flashlight.aim)からその向きへ移す「ひとつの回転」を作り、
//      ライトの向き・手首の位置・ひじの向き・ライトの上の向きを、全部その回転で回す
//      → 腕の形を保ったまま、肩を中心に腕ごとそちらへ向く。手首だけがねじれたりしない
// できた形は ApplyArm で「次に近づく形」として使うので、カメラを速く回しても腕はなめらかについてくる。
// =============================================================================
bool PlayerAnimator::AimAngles(const SkinnedModel& model, float& yaw, float& pitch) const
{
	if (!m_Settings.lightFollowsCamera || !m_HasAimTarget)
	{
		return false;
	}
	const Matrix* shoulder = model.GetNodeGlobal(m_Shoulder);
	if (shoulder == nullptr)
	{
		return false;
	}

	// ---- 1. 照らしたい点をモデル空間(センチメートル)に直す ----
	const Vector3 targetModel = Vector3::Transform(m_AimTargetWorld, model.GetModelWorldMatrix().Invert());

	// ---- 2. ライトのあたりから、その点への向き(キャラクターから見た向き) ----
	const Vector3 from = shoulder->Translation() + ToModel(m_Settings.flashlight.hand);
	const Vector3 toTarget = targetModel - from;
	if (toTarget.Length() < 5.0f)
	{
		return false; // 近すぎると向きが定まらない
	}
	YawPitchOf(Vector3(toTarget.Dot(m_ModelRight), toTarget.y, toTarget.Dot(m_ModelForward)), yaw, pitch);

	// ---- 3. 腕を向けられる範囲に収める ----
	yaw = std::clamp(yaw, -m_Settings.aimYawLimitDeg * kDegToRad, m_Settings.aimYawLimitDeg * kDegToRad);
	pitch = std::clamp(pitch, -m_Settings.aimDownLimitDeg * kDegToRad, m_Settings.aimUpLimitDeg * kDegToRad);
	return true;
}

PlayerAnimator::ArmPose PlayerAnimator::AimedFlashlightPose(float yaw, float pitch) const
{
	ArmPose pose = WithUp(m_Settings.flashlight);
	float baseYaw = 0.0f;
	float basePitch = 0.0f;
	YawPitchOf(pose.aim, baseYaw, basePitch);

	// ---- 5. いつもの向き → 照らしたい向き の回転で、腕の形を丸ごと回す ----
	const Matrix rotation = AimRotation(baseYaw, basePitch, yaw, pitch);
	pose.aim = Vector3::TransformNormal(pose.aim, rotation);
	pose.hand = Vector3::TransformNormal(pose.hand, rotation);
	pose.pole = Vector3::TransformNormal(pose.pole, rotation);
	pose.up = Vector3::TransformNormal(pose.up, rotation);
	return pose;
}

void PlayerAnimator::TwistChain(SkinnedModel& model, const std::vector<int>& nodes, float yaw, float pitch) const
{
	if (nodes.empty())
	{
		return;
	}
	// 骨の数で等分して、根元から先へ少しずつ回す(1 本だけ大きく曲げると折れて見える)。
	// 上下はキャラクターの右を軸に(前 → 上へ起こす)、左右は真上を軸に回す
	const float count = static_cast<float>(nodes.size());
	const Quaternion step =
		Quaternion::CreateFromAxisAngle(m_ModelRight, -pitch / count) *
		Quaternion::CreateFromAxisAngle(Vector3(0.0f, 1.0f, 0.0f), yaw / count);
	for (const int node : nodes)
	{
		model.RotateNodeInModel(node, step);
	}
}

PlayerAnimator::ArmPose PlayerAnimator::WithUp(ArmPose pose) const
{
	if (pose.up.LengthSquared() < 0.0001f)
	{
		// 上 = 正面とキャラクターの右に直角な向き(正面が水平なら真上)
		pose.up = pose.aim.Cross(Vector3(1.0f, 0.0f, 0.0f));
		pose.up.Normalize();
	}
	return pose;
}

Matrix PlayerAnimator::ItemRotation(const Vector3& aim, const Vector3& up) const
{
	// 正面 = aim、上 = up を正面に直角になるように直したもの、右 = 上 × 正面(3 本が直角になるように)
	Vector3 forward = ToModel(aim);
	forward.Normalize();
	Vector3 itemUp = ToModel(up);
	itemUp -= forward * itemUp.Dot(forward);
	if (itemUp.LengthSquared() < 0.000001f)
	{
		itemUp = forward.Cross(m_ModelRight); // up が正面と同じ向きになってしまったとき
	}
	itemUp.Normalize();
	Vector3 right = itemUp.Cross(forward);
	right.Normalize();
	// 行ベクトルの座標: 1 行目 = 右、2 行目 = 上、3 行目 = 正面
	return Matrix(
		right.x, right.y, right.z, 0.0f,
		itemUp.x, itemUp.y, itemUp.z, 0.0f,
		forward.x, forward.y, forward.z, 0.0f,
		0.0f, 0.0f, 0.0f, 1.0f);
}

void PlayerAnimator::ProvideTurnCurves(const SkinnedModel& model, Player& player) const
{
	// アニメーションの「時間 → 回った角度」を、等間隔の点に直して渡す
	auto makeCurve = [&model](int clip)
	{
		Player::TurnCurve curve;
		const AnimationClip* animation = model.GetClip(clip);
		if (animation == nullptr || !animation->HasRootYaw())
		{
			return curve;
		}
		constexpr int kSamples = 64;
		curve.duration = animation->GetDuration();
		curve.yaw.resize(kSamples + 1);
		for (int i = 0; i <= kSamples; ++i)
		{
			curve.yaw[i] = animation->SampleRootYaw(curve.duration * static_cast<float>(i) / kSamples);
		}
		return curve;
	};
	player.SetTurnCurves(makeCurve(m_TurnLeft), makeCurve(m_TurnRight), makeCurve(m_QuickTurn));
}

void PlayerAnimator::Reset(SkinnedModel& model, const Player& player)
{
	model.SetPlaybackRate(1.0f);
	model.Play(m_Idle, 0.0f, true, true);
	m_TurnSerial = player.GetTurn().serial;
	const bool gun = player.GetEquipment() == Player::Equipment::Gun;
	m_CurrentArm = WithUp(gun ? m_Settings.gun : m_Settings.flashlight);
	m_GunWeight = gun ? 1.0f : 0.0f;
	m_LookYaw = 0.0f;
	m_LookPitch = 0.0f;
	m_AimWeight = 0.0f;
	m_GunAimYaw = 0.0f;
	m_GunAimPitch = 0.0f;
	m_Recoil = 0.0f;
	for (int foot = 0; foot < 2; ++foot)
	{
		m_FootLowest[foot] = 1000.0f;
		m_FootLifted[foot] = false;
	}
	m_PendingSteps = 0;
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

	// その場で向きを変えている間は、旋回のアニメーション。
	// 新しい旋回が始まったら最初から流し、プレイヤーと同じ速さで再生する
	// (プレイヤーの向きはこのアニメーションの腰の回転どおりに回るので、足の動きと合う)
	const Player::TurnState& turn = player.GetTurn();
	if (player.IsTurning())
	{
		const int clip = turn.kind == Player::TurnKind::Quick ? m_QuickTurn
			: turn.kind == Player::TurnKind::Left ? m_TurnLeft
			: m_TurnRight;
		if (clip >= 0)
		{
			const bool started = turn.serial != m_TurnSerial;
			m_TurnSerial = turn.serial;
			if (started)
			{
				model.Play(clip, turn.kind == Player::TurnKind::Quick ? kQuickTurnFadeSeconds : kTurnFadeSeconds, false, true);
			}
			model.SetPlaybackRate(turn.rate);
			return;
		}
	}
	m_TurnSerial = turn.serial;

	// 銃を構えている間は、構えたまま歩くアニメーションを混ぜて流す
	if (player.IsAiming() && m_AimIdle >= 0)
	{
		PlayAimBlend(model, player);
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

void PlayerAnimator::PlayAimBlend(SkinnedModel& model, const Player& player) const
{
	// 速度を、キャラクターから見た向き(x = 右、y = 前)に直す
	const Vector3 velocity = player.GetVelocity();
	const Vector3 facing = player.GetFacing();
	const Vector3 right(facing.z, 0.0f, -facing.x);
	const DirectX::SimpleMath::Vector2 local(velocity.Dot(right), velocity.Dot(facing));
	const float speed = local.Length();
	// 構えて立つ ⇔ 歩く の割合: 構えたまま歩く速さで 1
	const float walkSpeed = (std::max)(player.GetSettings().aimWalkSpeed, 0.1f);
	float moving = std::clamp(speed / walkSpeed, 0.0f, 1.0f);

	int clips[SkinnedModel::kMaxBlendClips];
	float weights[SkinnedModel::kMaxBlendClips];
	float rates[SkinnedModel::kMaxBlendClips];
	int count = 0;

	// 歩きは、進む向きに近いアニメーションほど多く混ぜる(斜め前なら、前と横を半分ずつ)
	float total = 0.0f;
	if (speed > 0.01f)
	{
		const DirectX::SimpleMath::Vector2 direction = local / speed;
		for (const AimWalk& walk : m_AimWalks)
		{
			if (count >= SkinnedModel::kMaxBlendClips - 1)
			{
				break;
			}
			const float weight = (std::max)(direction.Dot(walk.direction), 0.0f);
			clips[count] = walk.clip;
			weights[count] = weight;
			rates[count] = RateFor(model, walk.clip, speed); // 足が滑らない再生速度
			total += weight;
			++count;
		}
	}
	if (total > 0.0001f)
	{
		for (int i = 0; i < count; ++i)
		{
			weights[i] *= moving / total;
		}
	}
	else
	{
		count = 0;
		moving = 0.0f; // その向きへ進むアニメーションがなければ、立ったまま
	}
	clips[count] = m_AimIdle;
	weights[count] = 1.0f - moving;
	rates[count] = 1.0f;
	++count;

	model.PlayBlend(kAimBlendId, clips, weights, rates, count, kFadeSeconds);
	model.SetPlaybackRate(1.0f);
}

void PlayerAnimator::DetectFootsteps(const SkinnedModel& model, bool caught, float deltaTime)
{
	// 足首の高さ(モデル空間、cm。床 = 0)を見て、上がった足が下りてきて床に着いた瞬間を 1 歩とする。
	//   一番低かった高さ + footLiftHeight より上がったら「上げた」
	//   そのあと 一番低かった高さ + footContactHeight より下がったら「着いた」= 1 歩
	// 一番低い高さはアニメーションから覚える(少しずつ上へ戻して、しゃがみなどの変化にも合わせる)。
	// 歩き・走り・その場の旋回・構えたままの横歩きなど、足を踏み替えるアニメーションなら何でも鳴る。
	for (int foot = 0; foot < 2; ++foot)
	{
		const Matrix* global = m_FootNodes[foot] >= 0 ? model.GetNodeGlobal(m_FootNodes[foot]) : nullptr;
		if (global == nullptr)
		{
			continue;
		}
		const float height = global->Translation().y;
		m_FootLowest[foot] = (std::min)(m_FootLowest[foot] + m_Settings.footLowestRelax * deltaTime, height);
		if (caught)
		{
			m_FootLifted[foot] = false; // 倒れるときは足音を出さない
			continue;
		}
		if (height > m_FootLowest[foot] + m_Settings.footLiftHeight)
		{
			m_FootLifted[foot] = true;
		}
		else if (m_FootLifted[foot] && height < m_FootLowest[foot] + m_Settings.footContactHeight)
		{
			m_FootLifted[foot] = false;
			++m_PendingSteps;
		}
	}
}

int PlayerAnimator::TakeFootsteps()
{
	const int steps = m_PendingSteps;
	m_PendingSteps = 0;
	return steps;
}

bool PlayerAnimator::GunAimCorrection(const SkinnedModel& model, float& yaw, float& pitch) const
{
	yaw = 0.0f;
	pitch = 0.0f;
	if (!m_Settings.gunAimAtTarget || !m_HasAimTarget || !m_HasGrip)
	{
		return false;
	}
	const Matrix* hand = model.GetNodeGlobal(m_Hand);
	if (hand == nullptr)
	{
		return false;
	}
	// 今(アニメーションのまま)の銃の座標 = 手首から見た銃 × 手首
	Matrix gripMatrix = Matrix::CreateFromQuaternion(m_GunGrip.rotation);
	gripMatrix.Translation(m_GunGrip.position);
	const Matrix gun = gripMatrix * (*hand);
	const Vector3 muzzle(gun._31, gun._32, gun._33); // 3 行目 = 銃の正面(銃口の向き)

	const Vector3 targetModel = Vector3::Transform(m_AimTargetWorld, model.GetModelWorldMatrix().Invert());
	const Vector3 toTarget = targetModel - gun.Translation();
	if (toTarget.Length() < 30.0f)
	{
		return false; // 近すぎると向きが定まらない
	}
	// 銃口の向きと狙う向きを、キャラクターから見た左右・上下の角度にして、その差だけ回す
	auto character = [this](const Vector3& v) { return Vector3(v.Dot(m_ModelRight), v.y, v.Dot(m_ModelForward)); };
	float muzzleYaw, muzzlePitch, targetYaw, targetPitch;
	YawPitchOf(character(muzzle), muzzleYaw, muzzlePitch);
	YawPitchOf(character(toTarget), targetYaw, targetPitch);
	yaw = std::clamp(WrapAngle(targetYaw - muzzleYaw),
		-m_Settings.gunAimYawLimitDeg * kDegToRad, m_Settings.gunAimYawLimitDeg * kDegToRad);
	pitch = std::clamp(targetPitch - muzzlePitch,
		-m_Settings.gunAimDownLimitDeg * kDegToRad, m_Settings.gunAimUpLimitDeg * kDegToRad);
	return true;
}

void PlayerAnimator::ApplyArm(SkinnedModel& model, const Player& player, bool caught, float deltaTime)
{
	if (!model.IsLoaded() || m_Shoulder < 0 || m_Elbow < 0 || m_Hand < 0)
	{
		return;
	}

	// ---- 腕の形: 持っているものの形へ、少しずつ近づける(持ち替えのとき腕が動いて見える)----
	const bool holdingGun = player.GetEquipment() == Player::Equipment::Gun;
	// ライトはカメラの見ている所を照らす形、銃はいつもの下げた形
	float baseYaw = 0.0f;
	float basePitch = 0.0f;
	YawPitchOf(m_Settings.flashlight.aim, baseYaw, basePitch);
	float aimYaw = baseYaw;
	float aimPitch = basePitch;
	const bool aiming = !holdingGun && AimAngles(model, aimYaw, aimPitch);
	const ArmPose wanted = holdingGun ? WithUp(m_Settings.gun) : AimedFlashlightPose(aimYaw, aimPitch);
	if (!m_ArmInitialized)
	{
		m_CurrentArm = wanted;
		m_GunWeight = holdingGun ? 1.0f : 0.0f;
		m_ArmInitialized = true;
	}
	const float blend = SmoothFactor(m_Settings.armBlendRate, deltaTime);
	m_CurrentArm = LerpArm(m_CurrentArm, wanted, blend);
	m_GunWeight += ((holdingGun ? 1.0f : 0.0f) - m_GunWeight) * blend;

	// ---- 銃を構える: 腕はアニメーションの両手持ちへ、上半身は銃口が狙う所を向くようにひねる ----
	// (ひねる量は、アニメーションのままの姿勢で測る。背骨や腕を動かす前に)
	const bool gunAim = holdingGun && player.IsAiming() && !caught;
	const float aimBlend = SmoothFactor(m_Settings.gunAimBlendRate, deltaTime);
	m_AimWeight += ((gunAim ? 1.0f : 0.0f) - m_AimWeight) * aimBlend;
	float correctionYaw = 0.0f;
	float correctionPitch = 0.0f;
	if (gunAim)
	{
		GunAimCorrection(model, correctionYaw, correctionPitch);
	}
	m_GunAimYaw += (correctionYaw - m_GunAimYaw) * aimBlend;
	m_GunAimPitch += (correctionPitch - m_GunAimPitch) * aimBlend;
	if (!caught && m_AimWeight > 0.001f)
	{
		// 銃は両手で胸の前に持っているので、背骨だけで向ける(腕と銃は胸と一緒に回る)
		TwistChain(model, m_SpineNodes, m_GunAimYaw * m_AimWeight, m_GunAimPitch * m_AimWeight);
	}
	// 撃ったときの反動: 上半身を上へ跳ね上げ、なめらかに戻す
	m_Recoil -= m_Recoil * SmoothFactor(m_Settings.recoilRecoverRate, deltaTime);
	if (!caught && m_Recoil > 0.001f && m_AimWeight > 0.001f)
	{
		TwistChain(model, m_SpineNodes, 0.0f, m_Settings.recoilSpineDeg * kDegToRad * m_Recoil * m_AimWeight);
	}
	// 右腕の IK の効き具合(構えている間は 0 = アニメーションの腕のまま)
	const float ikWeight = holdingGun ? 1.0f - m_AimWeight : 1.0f;

	// ---- 体ごとそちらを向く: 向けた角度(いつもの向きとの差)を、上半身と頭にも分ける ----
	//   上半身(背骨): 一部をひねる・反らす。肩ごとそちらを向くので、腕は残りの角度だけ回せばよい
	//   首と頭     : 上半身で向いた残りのほとんどを受け持ち、照らしている所を見る
	// (左右に大きく向けたときは、Game.cpp で足ごと体の向きも変えている)
	m_LookYaw += ((aiming ? aimYaw - baseYaw : 0.0f) - m_LookYaw) * blend;
	m_LookPitch += ((aiming ? aimPitch - basePitch : 0.0f) - m_LookPitch) * blend;
	if (!caught)
	{
		const float spineYaw = m_LookYaw * m_Settings.aimSpineYawShare;
		const float spinePitch = m_LookPitch * m_Settings.aimSpinePitchShare;
		TwistChain(model, m_SpineNodes, spineYaw, spinePitch); // 肩の位置が変わるので、腕の IK より先に
		TwistChain(model, m_HeadNodes,
			(m_LookYaw - spineYaw) * m_Settings.aimHeadShare,
			(m_LookPitch - spinePitch) * m_Settings.aimHeadShare);
	}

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
	const Matrix itemRotation = ItemRotation(m_CurrentArm.aim, m_CurrentArm.up);

	// IK で書き換える前の(アニメーションの)腕と指の形を覚えておく。構えの切り替え中は
	// IK の形とこの形を ikWeight で混ぜる
	const bool useIK = !caught && ikWeight > 0.001f;
	const bool mixIK = useIK && ikWeight < 0.999f;
	std::vector<int> armNodes;
	std::vector<Quaternion> animatedRotations;
	if (mixIK)
	{
		armNodes = { m_Shoulder, m_Elbow, m_Hand };
		armNodes.insert(armNodes.end(), m_FingerNodes.begin(), m_FingerNodes.end());
		for (const int node : armNodes)
		{
			animatedRotations.push_back(model.GetLocalRotation(node));
		}
	}

	// ---- 右腕の IK と手首の向き(倒れるアニメーションのときと、構えているときは使わない)----
	if (useIK)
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

	// 3. 指をお手本の形にする(倒れるときも、物を握ったまま。構えているときはアニメーションの指のまま)
	if (grip && (caught || useIK))
	{
		for (std::size_t i = 0; i < m_FingerNodes.size(); ++i)
		{
			model.SetLocalRotation(m_FingerNodes[i], m_FingerRotations[i]);
		}
	}
	// 4. 構えの切り替え中: アニメーションの腕と IK の腕を混ぜる
	if (mixIK)
	{
		for (std::size_t i = 0; i < armNodes.size(); ++i)
		{
			const Quaternion solved = model.GetLocalRotation(armNodes[i]);
			model.SetLocalRotation(armNodes[i], Quaternion::Slerp(animatedRotations[i], solved, ikWeight));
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
