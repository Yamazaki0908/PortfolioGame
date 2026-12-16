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

	// x が from → to の間を、0 → 1 へなめらかに(始めと終わりがゆっくり)
	float EaseBetween(float x, float from, float to)
	{
		const float t = std::clamp((x - from) / (std::max)(to - from, 0.001f), 0.0f, 1.0f);
		return t * t * (3.0f - 2.0f * t);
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
	m_StandToCrouch = model.AddClip(folder + "Standing To Crouched.fbx");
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
		std::snprintf(line, sizeof(line), "  aim walk: %s goes right %.2f, forward %.2f at %.2f m/s\n", name,
			walk.direction.x, walk.direction.y, animation->GetRootMotionSpeed() * kModelScale);
		OutputDebugStringA(line);
		std::fputs(line, stdout);
	}

	const Skeleton& skeleton = model.GetSkeleton();
	m_Shoulder = skeleton.FindNode("mixamorig:RightArm");
	m_Elbow = skeleton.FindNode("mixamorig:RightForeArm");
	m_Hand = skeleton.FindNode("mixamorig:RightHand");
	m_LeftShoulder = skeleton.FindNode("mixamorig:LeftArm");
	m_LeftElbow = skeleton.FindNode("mixamorig:LeftForeArm");
	m_LeftHand = skeleton.FindNode("mixamorig:LeftHand");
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
	m_ChestNode = skeleton.FindNode("mixamorig:Spine2");
	m_HipsNode = skeleton.FindNode("mixamorig:Hips");
	// 足音: 足首の骨が床に着いた瞬間を調べる
	m_FootNodes[0] = skeleton.FindNode("mixamorig:LeftFoot");
	m_FootNodes[1] = skeleton.FindNode("mixamorig:RightFoot");
	// しゃがみで腰を落とすときの脚
	m_Legs[0] = { skeleton.FindNode("mixamorig:LeftUpLeg"), skeleton.FindNode("mixamorig:LeftLeg"), m_FootNodes[0] };
	m_Legs[1] = { skeleton.FindNode("mixamorig:RightUpLeg"), skeleton.FindNode("mixamorig:RightLeg"), m_FootNodes[1] };

	// 体に付ける小物(ホルスターの銃)とリロードの基準: 立ち姿(Idle の最初)での胸・腰・右の太ももの行列
	if (const AnimationClip* idle = model.GetClip(m_Idle))
	{
		Pose pose;
		skeleton.GetBindPose(pose);
		idle->Sample(0.0f, pose);
		std::vector<Matrix> globals;
		skeleton.ComputeGlobals(pose, globals);
		if (m_ChestNode >= 0) { m_ChestReference = globals[m_ChestNode]; }
		if (m_HipsNode >= 0) { m_HipsReference = globals[m_HipsNode]; }
		if (m_Legs[1].upper >= 0) { m_ThighReference = globals[m_Legs[1].upper]; }
	}

	// 握る形のお手本(銃を握って構えているアニメーション)
	LoadGrip(model, folder + "Pistol Idle.fbx");
}

void PlayerAnimator::LoadGrip(SkinnedModel& model, const std::string& path)
{
	m_HasGrip = false;
	m_FingerNodes.clear();
	m_FingerRotations.clear();
	m_FingerBindRotations.clear();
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
		m_FingerBindRotations.push_back(nodes[node].bind.rotation);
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

	// 手の指す向き = 手首 → 中指の付け根(手首をまっすぐにすると、前腕と同じ向きになる)。
	// 手首から見た向き(回転だけ)で覚えておく
	// (中指の骨がなければ、お手本の手は正面へ銃を向けているので、正面とする)
	const int middle = skeleton.FindNode("mixamorig:RightHandMiddle1");
	m_ReferenceHandPoint = middle >= 0 ? globals[middle].Translation() - m_ReferenceHand.Translation() : m_ModelForward;
	m_ReferenceHandPoint.Normalize();
	{
		Vector3 scale, position;
		Quaternion handRotation;
		Matrix(m_ReferenceHand).Decompose(scale, handRotation, position);
		Quaternion inverse;
		handRotation.Inverse(inverse);
		m_HandPointLocal = Vector3::Transform(m_ReferenceHandPoint, inverse);
		m_HandPointLocal.Normalize();
	}

	// ---- 4. 銃の握り方 ----
	// Pistol Idle は銃をまっすぐ前へ向けているので、銃口 = キャラクターの正面、銃の上 = 真上とする。
	m_GunGrip = MakeGrip(m_ModelForward, Vector3(0.0f, 1.0f, 0.0f));
	m_HasGrip = true;

	// ---- 5. 両手持ちの左手: お手本は両手で銃を握っているので、銃から見た左手と、左手の指の形を覚える ----
	m_HasLeftGrip = false;
	m_LeftFingerNodes.clear();
	m_LeftFingerRotations.clear();
	m_LeftRingNodes.clear();
	if (m_LeftHand >= 0)
	{
		for (int node = 0; node < static_cast<int>(nodes.size()); ++node)
		{
			for (int parent = nodes[node].parent; parent >= 0; parent = nodes[parent].parent)
			{
				if (parent == m_LeftHand)
				{
					m_LeftFingerNodes.push_back(node);
					m_LeftFingerRotations.push_back(pose[node].rotation);
					// ペンライトを通す握りこぶしの穴の真ん中は、親指以外の指の骨の平均(右手の銃の握りと同じ考え方)
					if (nodes[node].name.find("Thumb") == std::string::npos)
					{
						m_LeftRingNodes.push_back(node);
					}
					break;
				}
			}
		}
		// お手本の銃の座標 = 手首から見た銃 × 手首。銃から見た左手 = 左手 × 銃の逆行列
		Matrix gunInHand = Matrix::CreateFromQuaternion(m_GunGrip.rotation);
		gunInHand.Translation(m_GunGrip.position);
		const Matrix gun = gunInHand * m_ReferenceHand;
		m_LeftHandInGun = globals[m_LeftHand] * gun.Invert();
		m_HasLeftGrip = true;

		// 左手首の座標で見た、指の向き(手首 → 中指の付け根)・手のひらの向き・手のひらの中心。
		// 左手は「小指 → 人差し指」の向き × 指の向き が手のひらの向き(右手とは逆の順)
		const int leftMiddle = skeleton.FindNode("mixamorig:LeftHandMiddle1");
		const int leftIndex = skeleton.FindNode("mixamorig:LeftHandIndex1");
		const int leftPinky = skeleton.FindNode("mixamorig:LeftHandPinky1");
		if (leftMiddle >= 0 && leftIndex >= 0 && leftPinky >= 0)
		{
			const Vector3 wrist = globals[m_LeftHand].Translation();
			Vector3 finger = globals[leftMiddle].Translation() - wrist;
			const Vector3 across = globals[leftIndex].Translation() - globals[leftPinky].Translation();
			Vector3 palm = across.Cross(finger);
			finger.Normalize();
			palm.Normalize();
			Vector3 scale, position;
			Quaternion rotation;
			Matrix(globals[m_LeftHand]).Decompose(scale, rotation, position);
			Quaternion inverse;
			rotation.Inverse(inverse);
			m_LeftFingerLocal = Vector3::Transform(finger, inverse);
			m_LeftPalmLocal = Vector3::Transform(palm, inverse);
			m_LeftPalmCenterLocal = Vector3::Transform((globals[leftMiddle].Translation() - wrist) * 0.55f, inverse);
			char line[200];
			std::snprintf(line, sizeof(line), "  left hand (reference): palm faces (%.2f, %.2f, %.2f), fingers (%.2f, %.2f, %.2f)\n",
				palm.x, palm.y, palm.z, finger.x, finger.y, finger.z);
			OutputDebugStringA(line);
			std::fputs(line, stdout);
		}

		// マガジンを握る左手の指: 右手の同じ名前の指(銃のグリップを握っている)の回転を、左右反転して使う
		m_LeftMagFingerRotations = m_LeftFingerRotations;
		for (std::size_t i = 0; i < m_LeftFingerNodes.size(); ++i)
		{
			std::string name = nodes[m_LeftFingerNodes[i]].name;
			const std::size_t side = name.find("Left");
			if (side == std::string::npos)
			{
				continue;
			}
			name.replace(side, 4, "Right");
			for (std::size_t j = 0; j < m_FingerNodes.size(); ++j)
			{
				if (nodes[m_FingerNodes[j]].name == name)
				{
					// 左右の骨は、体の左右(X)で鏡に映した向きになっているので、回転も X で鏡に映す
					const Quaternion& q = m_FingerRotations[j];
					m_LeftMagFingerRotations[i] = Quaternion(q.x, -q.y, -q.z, q.w);
					break;
				}
			}
		}

		// ペンライトを握る左手の指: 銃のグリップを握る形(上)は太いグリップに合わせた半開きなので、細いペンライトでは
		// 「手で丸を作っている」ように見える。最初の姿勢(指がまっすぐ)から銃の握りへの曲がり方を、同じ向きにもっと進めて、
		// 指をしっかり握り込んだ形にする(親指は少しだけ進めて、人差し指と中指の上にかぶせる)
		m_LeftLightFingerRotations = m_LeftMagFingerRotations;
		for (std::size_t i = 0; i < m_LeftFingerNodes.size(); ++i)
		{
			const bool thumb = nodes[m_LeftFingerNodes[i]].name.find("Thumb") != std::string::npos;
			const float curl = thumb ? kLightThumbCurl : kLightFingerCurl;
			m_LeftLightFingerRotations[i] = Quaternion::Slerp(
				nodes[m_LeftFingerNodes[i]].bind.rotation, m_LeftMagFingerRotations[i], curl);
			m_LeftLightFingerRotations[i].Normalize();
		}

		// ペンライトを通す握りこぶしの穴の真ん中: 左手の指をペンライトを握る形にした姿勢で、親指以外の指の骨の平均を、
		// 左手首の座標で覚えておく(ペンライトはここに通す)
		if (!m_LeftRingNodes.empty())
		{
			Pose fist = pose;
			for (std::size_t i = 0; i < m_LeftFingerNodes.size(); ++i)
			{
				fist[m_LeftFingerNodes[i]].rotation = m_LeftLightFingerRotations[i];
			}
			std::vector<Matrix> fistGlobals;
			skeleton.ComputeGlobals(fist, fistGlobals);
			Vector3 center(0.0f, 0.0f, 0.0f);
			for (const int node : m_LeftRingNodes)
			{
				center += fistGlobals[node].Translation();
			}
			center /= static_cast<float>(m_LeftRingNodes.size());
			m_LeftRingCenterLocal = Vector3::Transform(center, fistGlobals[m_LeftHand].Invert());
		}
	}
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

// =============================================================================
// ペンライトをカメラの見ている所へ向ける(銃をしまっているとき)
//
//   1. 照らしたい点(ワールド)を、モデルのワールド行列の逆行列でモデル空間に直す
//   2. ライトのあたり(左肩 + いつもの手首の位置)から、その点への向きを求め、
//      キャラクターから見た左右の角度(yaw)と上下の角度(pitch)にする
//   3. 腕が後ろに回らないよう、角度を決めた範囲に収める
//   4. 角度の一部は上半身のひねりで受け持つ(TwistSpine。肩ごと少しそちらを向く)
//   5. いつもの向き(flashlight.aim)からその向きへ移す「ひとつの回転」を作り、
//      ライトの向き・手首の位置・ひじの向き・ライトの上の向きを、全部その回転で回す
//      → 腕の形を保ったまま、肩を中心に腕ごとそちらへ向く。手首だけがねじれたりしない
// できた形は ApplyArm で「次に近づく形」として使うので、カメラを速く回しても腕はなめらかについてくる。
// =============================================================================
bool PlayerAnimator::AimAngles(const SkinnedModel& model, float yawLimit, float& yaw, float& pitch) const
{
	if (!m_Settings.lightFollowsCamera || !m_HasAimTarget)
	{
		return false;
	}
	const Matrix* shoulder = m_LeftShoulder >= 0 ? model.GetNodeGlobal(m_LeftShoulder) : nullptr;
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
	yaw = std::clamp(yaw, -yawLimit, yawLimit);
	pitch = std::clamp(pitch, -m_Settings.aimDownLimitDeg * kDegToRad, m_Settings.aimUpLimitDeg * kDegToRad);
	return true;
}

PlayerAnimator::ArmPose PlayerAnimator::FlashlightBase() const
{
	ArmPose pose = LerpArm(WithUp(m_Settings.flashlight), WithUp(m_Settings.flashlightRun), m_RunWeight);
	// しゃがんでいるときは手を上げて前へ(止まっているとき・歩くときを、歩いている度合いで混ぜる)
	pose.hand += Vector3::Lerp(m_Settings.flashlightCrouchOffset, m_Settings.flashlightCrouchWalkOffset, m_CrouchMove) * m_CrouchWeight;
	pose.pole = Vector3::Lerp(pose.pole, m_Settings.flashlightCrouchWalkPole, m_CrouchWeight * m_CrouchMove); // 歩くときはひじを張り出す
	return LeftLightPose(pose);
}

PlayerAnimator::ArmPose PlayerAnimator::GunBase() const
{
	// 左手がペンライトでふさがっているときは、右手だけで体の横に下げて持つ。
	// しまうと左手が空くので、両手の低い構えに戻す(出し入れの進みで混ぜる)
	const float oneHand = m_Settings.gunOneHandedWithLight ? m_LightHand : 0.0f;
	const ArmPose carry = LerpArm(WithUp(m_Settings.gun), WithUp(m_Settings.gunOneHand), oneHand);
	ArmPose pose = LerpArm(carry, WithUp(m_Settings.gunRun), m_RunWeight);
	// しゃがんでいるときは銃を上げる(止まっているとき・歩くときを、歩いている度合いで混ぜる)
	pose.hand += Vector3::Lerp(m_Settings.gunCrouchOffset, m_Settings.gunCrouchWalkOffset, m_CrouchMove) * m_CrouchWeight;
	const float walk = m_CrouchWeight * m_CrouchMove;
	pose.pole = Vector3::Lerp(pose.pole, m_Settings.gunCrouchWalkPole, walk); // 歩くときはひじを張り出す
	// しゃがみ歩きの銃口の向き(向きを変えたら、上の向きも決め直す)
	if (walk > 0.001f)
	{
		pose.aim = Vector3::Lerp(pose.aim, m_Settings.gunCrouchWalkAim, walk);
		pose.up = Vector3::Zero;
		pose = WithUp(pose);
	}
	return pose;
}

float PlayerAnimator::GunSwing() const
{
	// 両手で握って歩くときは小さく。片手なら歩くときも腕ごと振る
	const float oneHand = m_Settings.gunOneHandedWithLight ? m_LightHand : 0.0f;
	const float walk = m_Settings.gunSwingWalk + (m_Settings.gunSwingOneHand - m_Settings.gunSwingWalk) * oneHand;
	return walk + (m_Settings.gunSwingRun - walk) * m_RunWeight;
}

Matrix PlayerAnimator::SocketFrame(const SkinnedModel& model, int node, const Matrix& reference,
	const Vector3& offset, const Vector3& aim, const Vector3& up) const
{
	// 立ち姿での小物の座標 = 向き(aim・up)+ 位置(立ち姿の骨 + offset)。
	// 骨から見た関係(立ち姿の小物 × 立ち姿の骨の逆行列)を、今の骨に掛ける
	Matrix frame = ItemRotation(aim, up);
	frame.Translation(reference.Translation() + ToModel(offset));
	const Matrix* now = node >= 0 ? model.GetNodeGlobal(node) : nullptr;
	if (now == nullptr)
	{
		return frame;
	}
	return frame * reference.Invert() * (*now);
}

// =============================================================================
// 銃を出す・しまう動き(Mixamo に出し入れのアニメーションはないので、右腕の IK で手続き的に動かす)
//
// 出し入れの進み s(0 = しまっている、1 = 手に持っている。Player が swapSeconds かけて動かす)で、右手の目標をつなぐ:
//   0 → swapGunAt : 下ろしている右手(アニメーションのまま)を、右太もものホルスターへ伸ばす(ここで銃をつかむ)
//   swapGunAt → 1 : 銃を真上へ抜き出し、銃口を前へ起こしながらいつもの低い構えへ。終わり際に左手を添える
// しまうときは、同じ道を逆にたどる(s が 1 から 0 へ戻る)。ペンライトはずっと左手に持ったまま。
// ホルスターでは、手首の目標 = ホルスターの銃の座標 × (手首から見た銃)の逆。なので、
// 銃を手からホルスターへ(ホルスターから手へ)付け替えても、銃は同じ所にあって飛ばない。
// 区切りごとになめらかに止まる(smoothstep)ので、つかむ・離す瞬間に手が一瞬止まって見える。
// =============================================================================
bool PlayerAnimator::ApplySwap(SkinnedModel& model, const Player& player, const Vector3& armSwing)
{
	const Settings& set = m_Settings;
	const Matrix* shoulder = model.GetNodeGlobal(m_Shoulder);
	const Matrix* elbowNow = model.GetNodeGlobal(m_Elbow);
	const Matrix* handNow = model.GetNodeGlobal(m_Hand);
	if (!set.swapMotion || !player.IsSwapping() || !m_HasGrip || !set.grip ||
		shoulder == nullptr || elbowNow == nullptr || handNow == nullptr)
	{
		return false;
	}
	const Player::Settings& timing = player.GetSettings();
	const float s = player.GetSwapPosition();
	const float gunAt = std::clamp(timing.swapGunAt, 0.1f, 0.9f);

	Matrix gunInHand = Matrix::CreateFromQuaternion(m_GunGrip.rotation);
	gunInHand.Translation(m_GunGrip.position);
	const ArmPose gunPose = GunBase();
	gunInHand = Matrix::CreateTranslation(gunPose.itemOffset) * gunInHand; // 銃 = ずれ × 手首から見た銃 × 手首(ApplyArm と同じ)

	// ---- 右手首の目標(位置・向き・ひじを向ける方向)----
	struct Key
	{
		Vector3 position;
		Quaternion rotation;
		Vector3 pole;
	};
	auto keyOf = [](const Matrix& hand, const Vector3& pole)
	{
		Key key;
		Vector3 scale;
		Matrix(hand).Decompose(scale, key.rotation, key.position);
		key.pole = pole;
		return key;
	};
	// 空いた右手: 今のアニメーションの手首のまま(歩けば一緒に振れる)
	const Key rest = keyOf(*handNow, elbowNow->Translation() - shoulder->Translation());
	// 銃のいつもの形の手首: 位置 = 肩 + 手首の位置(+ 腕の振り)、向き = 銃から見た手首 × 銃の向き
	Key gun;
	{
		Matrix handInItem = gunInHand.Invert();
		handInItem.Translation(Vector3::Zero);
		const float gunSwing = GunSwing();
		Matrix hand = handInItem * ItemRotation(gunPose.aim, gunPose.up);
		hand.Translation(shoulder->Translation() + ToModel(gunPose.hand + armSwing * gunSwing));
		gun = keyOf(hand, ToModel(gunPose.pole));
	}
	const Key holster = keyOf(gunInHand.Invert() * m_HolsterFrame, ToModel(set.swapHolsterPole));

	auto mix = [](const Key& a, const Key& b, float t)
	{
		Key key;
		key.position = Vector3::Lerp(a.position, b.position, t);
		key.rotation = Quaternion::Slerp(a.rotation, b.rotation, t);
		key.pole = Vector3::Lerp(a.pole, b.pole, t);
		return key;
	};
	// 抜き出した所: ホルスターの手を、銃口の反対(真上)へ swapDrawPull だけ引き上げたもの
	Key pulled = holster;
	{
		Vector3 muzzle = Vector3::TransformNormal(Vector3(0.0f, 0.0f, 1.0f), m_HolsterFrame);
		muzzle.Normalize();
		pulled.position -= muzzle * set.swapDrawPull;
	}
	Key want;
	Vector3 bulge = Vector3::Zero; // キャラクターから見た向き(cm)
	if (s < gunAt)
	{
		const float t = EaseBetween(s, 0.0f, gunAt);
		want = mix(rest, holster, t);
		bulge = 4.0f * t * (1.0f - t) * set.swapReachBulge;
	}
	else
	{
		// まず真上へ引き抜き(向きはホルスターのまま)、それから銃口を前へ起こしながら構えへ運ぶ
		const float pullEnd = gunAt + (1.0f - gunAt) * std::clamp(set.swapDrawPullShare, 0.05f, 0.9f);
		if (s < pullEnd)
		{
			want = mix(holster, pulled, EaseBetween(s, gunAt, pullEnd));
		}
		else
		{
			const float t = EaseBetween(s, pullEnd, 1.0f);
			want = mix(pulled, gun, t);
			bulge = 4.0f * t * (1.0f - t) * set.swapDrawBulge;
			// 向きは、途中で銃口を前下がりにした形を通る(下 → 前下がり → 構え。銃口で体や脚を払わない)
			Matrix handInItem = gunInHand.Invert();
			handInItem.Translation(Vector3::Zero);
			Quaternion middle;
			{
				Vector3 scale, position;
				Matrix(handInItem * ItemRotation(set.swapDrawMidAim, set.swapDrawMidUp)).Decompose(scale, middle, position);
			}
			want.rotation = t < 0.5f
				? Quaternion::Slerp(holster.rotation, middle, t * 2.0f)
				: Quaternion::Slerp(middle, gun.rotation, t * 2.0f - 1.0f);
		}
	}
	want.position += ToModel(bulge);

	// ---- 右腕の IK と手首の向き。指は、ホルスターへ手を伸ばしながら握る形にしていく ----
	std::vector<Quaternion> animatedFingers;
	animatedFingers.reserve(m_FingerNodes.size());
	for (const int node : m_FingerNodes)
	{
		animatedFingers.push_back(model.GetLocalRotation(node));
	}
	model.ApplyTwoBoneIK(m_Shoulder, m_Elbow, m_Hand, want.position, want.pole);
	model.OrientBone(m_Elbow, m_Hand, Matrix::CreateFromQuaternion(want.rotation), set.forearmTwistShare);
	const float close = EaseBetween(s, gunAt * 0.5f, gunAt);
	for (std::size_t i = 0; i < m_FingerNodes.size(); ++i)
	{
		model.SetLocalRotation(m_FingerNodes[i], Quaternion::Slerp(animatedFingers[i], m_FingerRotations[i], close));
	}
	model.RefreshBones();

	// ---- 銃の座標: つかむまではホルスター、つかんでからは手と一緒 ----
	const Matrix* hand = model.GetNodeGlobal(m_Hand);
	if (hand == nullptr)
	{
		return true;
	}
	m_ItemInHand = gunInHand;
	m_ItemFrame = gunInHand * (*hand);
	m_GunFrame = m_HolsterFrame;
	if (s > gunAt)
	{
		// つかんだ直後は、ホルスターの位置から手の位置へなめらかに移す(手が届ききらない差を、抜き出す動きで埋める)
		const Matrix inHand = gunInHand * (*hand);
		const float slide = EaseBetween(s, gunAt, gunAt + set.swapDrawSlide);
		Vector3 scale, fromPosition, toPosition;
		Quaternion fromRotation, toRotation;
		Matrix(m_HolsterFrame).Decompose(scale, fromRotation, fromPosition);
		Matrix(inHand).Decompose(scale, toRotation, toPosition);
		m_GunFrame = Matrix::CreateFromQuaternion(Quaternion::Slerp(fromRotation, toRotation, slide));
		m_GunFrame.Translation(Vector3::Lerp(fromPosition, toPosition, slide));
		m_ItemFrame = m_GunFrame;
	}
	return true;
}

// =============================================================================
// 銃に左手を添える
//
// A. ペンライトを左手に持っているとき(構えているときだけ。構えていないときは片手で持つ):
//    左手はペンライトをアイスピック持ちで握ったまま、そのこぶしを右手の下に添える。
//    ペンライトは銃身と同じ向きにそろえ、銃身の下から銃口の先を照らす:
//      1. ペンライトの目標の座標 = 銃身のまわりに回し、ずらした所 × 銃の座標
//      2. 左手の目標 = (左手首から見たペンライト)の逆 × ペンライトの目標(ペンライトを握ったまま手を置く)
//      3. 左腕を 2 本の骨の IK で目標へ伸ばし、手首の向きを目標に合わせる。指は握ったまま
//    構えているときは、左の前腕を体の前で横にして右手首の下へ交差させ、左手の甲を右手首の下に当てる
//    (アイスピック持ちのままなので、レンズは小指側 = 前を向く)。
//    gunOneHandedWithLight を切ると、構えていないときも低い構え(gunLight*)で添え、構えの重みで混ぜる。
// B. ペンライトをしまっているとき(構えていないときの両手持ち。構えている間はアニメーションの両手持ちのまま):
//    お手本(Pistol Idle)の「銃から見た左手」を、銃身のまわりに回して右へ寄せてから、今の銃の座標に掛ける。
//    指もお手本の形(銃を包む形)にする。
// 出し入れの途中・走るとき(片手で持つ)は、今の左腕の形と混ぜる。
// =============================================================================
void PlayerAnimator::SupportGunWithLeftHand(SkinnedModel& model, bool caught)
{
	const bool lightInHand = m_LightPosition >= 0.999f;
	const float run = m_Settings.gunRunOneHanded ? m_RunWeight : 0.0f;
	float twoHanded = 0.0f;
	if (lightInHand)
	{
		// A. 構えていないときは片手で持つ(ペンライトを持っている間・走るとき)ので、左手はペンライトを持つ形のまま
		twoHanded = m_Settings.gunOneHandedWithLight ? m_AimWeight : 1.0f - run * (1.0f - m_AimWeight);
	}
	else
	{
		// B. 構えている間はアニメーションの両手持ち、走るときは片手で下げて持つ。
		// ペンライトの出し入れの途中もここで銃に添えておく(ApplyLightSwap は、この手からポーチへ動かす)
		twoHanded = (1.0f - m_AimWeight) * (1.0f - run);
	}
	const float weight = m_GunWeight * m_SupportWeight * twoHanded;
	if (caught || !m_HasLeftGrip || !m_HasGrip || !m_Settings.grip || !m_Settings.gunTwoHanded || weight < 0.001f ||
		m_LeftShoulder < 0 || m_LeftElbow < 0)
	{
		return;
	}
	// 混ぜるために、今の左腕と指の回転を覚えておく
	std::vector<int> nodes = { m_LeftShoulder, m_LeftElbow, m_LeftHand };
	nodes.insert(nodes.end(), m_LeftFingerNodes.begin(), m_LeftFingerNodes.end());
	std::vector<Quaternion> before;
	before.reserve(nodes.size());
	for (const int node : nodes)
	{
		before.push_back(model.GetLocalRotation(node));
	}

	// ---- 1・2. 左手の目標 ----
	const float aim = lightInHand ? m_AimWeight : 0.0f;
	Matrix target;
	if (lightInHand)
	{
		// ペンライトの目標(銃の座標で回してずらしてから、今の銃の座標に掛ける)。
		// 構えているときは、左腕を右手首の下へ交差させる持ち方(aimLight*)へ、構えの重みで移す
		const float roll = m_Settings.gunLightRollDeg + (m_Settings.aimLightRollDeg - m_Settings.gunLightRollDeg) * aim;
		const Vector3 offset = Vector3::Lerp(m_Settings.gunLightOffset, m_Settings.aimLightOffset, aim);
		const Matrix light = Matrix::CreateRotationZ(roll * kDegToRad) * Matrix::CreateTranslation(offset) * m_ItemFrame;
		target = LightInLeftHand().Invert() * light;
	}
	else
	{
		// お手本の左手を、銃身の軸(銃の正面 = z)のまわりに回し、銃へ寄せてから、今の銃の座標に掛ける
		const Matrix adjust = Matrix::CreateRotationZ(m_Settings.gunLeftGripTurnDeg * kDegToRad) *
			Matrix::CreateTranslation(m_Settings.gunLeftGripOffset);
		target = m_LeftHandInGun * adjust * m_ItemFrame;
	}
	Vector3 scale;
	Vector3 position;
	Quaternion rotation;
	Matrix(target).Decompose(scale, rotation, position);

	// ---- 3. 左腕の IK と手首の向き ----
	// 左ひじの向き(しゃがんでいるときは、腕を体から離す向きへ)
	const Vector3 lowPole = Vector3::Lerp(m_Settings.gunLeftPole,
		Vector3::Lerp(m_Settings.gunCrouchLeftPole, m_Settings.gunCrouchWalkLeftPole, m_CrouchMove), m_CrouchWeight);
	const Vector3 leftPole = Vector3::Lerp(lowPole, m_Settings.aimLeftPole, aim);
	model.ApplyTwoBoneIK(m_LeftShoulder, m_LeftElbow, m_LeftHand, position, ToModel(leftPole));
	model.OrientBone(m_LeftElbow, m_LeftHand, Matrix::CreateFromQuaternion(rotation), m_Settings.forearmTwistShare);
	// 指: ペンライトを持っているときは握ったまま、しまっているときはお手本の銃を包む形
	if (!lightInHand && m_LeftFingerRotations.size() == m_LeftFingerNodes.size())
	{
		for (std::size_t i = 0; i < m_LeftFingerNodes.size(); ++i)
		{
			model.SetLocalRotation(m_LeftFingerNodes[i], m_LeftFingerRotations[i]);
		}
	}

	// 出し入れの途中・走り出し・構えの切り替えの途中は、今の左腕と混ぜる
	if (weight < 0.999f)
	{
		for (std::size_t i = 0; i < nodes.size(); ++i)
		{
			const Quaternion solved = model.GetLocalRotation(nodes[i]);
			model.SetLocalRotation(nodes[i], Quaternion::Slerp(before[i], solved, weight));
		}
	}
	model.RefreshBones();
}

void PlayerAnimator::Kick()
{
	m_Recoil.Kick(1.0f, m_Settings.recoilFrequency, m_Settings.recoilDamping);
	m_RecoilSide = RecoilSpring::RandomSigned(m_RecoilSeed);
}

void PlayerAnimator::ApplyGunRecoil(SkinnedModel& model, float amount)
{
	if (std::fabs(amount) < 0.0005f || !m_HasGrip || !m_Settings.grip)
	{
		return;
	}
	const Matrix* handNow = model.GetNodeGlobal(m_Hand);
	const Matrix* shoulderNow = model.GetNodeGlobal(m_Shoulder);
	const Matrix* elbowNow = model.GetNodeGlobal(m_Elbow);
	if (handNow == nullptr || shoulderNow == nullptr || elbowNow == nullptr)
	{
		return;
	}
	// 跳ね上げる前の、銃から見た両手(両手とも、銃を握ったまま一緒に動かす)
	const Matrix gunBefore = m_ItemFrame;
	const Matrix gunInverse = gunBefore.Invert();
	const Matrix handInGun = (*handNow) * gunInverse;
	const Vector3 pole = elbowNow->Translation() - shoulderNow->Translation();
	const Matrix* leftNow = m_LeftHand >= 0 ? model.GetNodeGlobal(m_LeftHand) : nullptr;
	const Matrix* leftShoulderNow = m_LeftShoulder >= 0 ? model.GetNodeGlobal(m_LeftShoulder) : nullptr;
	const Matrix* leftElbowNow = m_LeftElbow >= 0 ? model.GetNodeGlobal(m_LeftElbow) : nullptr;
	const bool moveLeft = m_Settings.gunTwoHanded && leftNow != nullptr && leftShoulderNow != nullptr && leftElbowNow != nullptr;
	const Matrix leftInGun = moveLeft ? (*leftNow) * gunInverse : Matrix::Identity;
	const Vector3 leftPole = moveLeft ? leftElbowNow->Translation() - leftShoulderNow->Translation() : Vector3::Zero;

	// ---- 1. 銃の動き(銃の座標で考える。握る所が原点、正面 = +z、上 = +y)----
	//   左右へ少しぶれ(y 軸まわり)、銃口を上へ(x 軸まわりに -)、手前へ(-z)下がる。
	//   行ベクトルなので、銃の中での動き × 今の銃の座標 = 動いた後の銃の座標
	const Matrix motion =
		Matrix::CreateRotationY(m_Settings.recoilSideDeg * kDegToRad * m_RecoilSide * amount) *
		Matrix::CreateRotationX(-m_Settings.recoilGunFlipDeg * kDegToRad * amount) *
		Matrix::CreateTranslation(0.0f, 0.0f, -m_Settings.recoilKickBack * amount);
	const Matrix gunAfter = motion * gunBefore;

	// ---- 2. 右手: 銃から見た手首はそのまま → 手首 = 銃から見た手首 × 動いた後の銃 ----
	Vector3 scale;
	Vector3 position;
	Quaternion rotation;
	Matrix(handInGun * gunAfter).Decompose(scale, rotation, position);
	model.ApplyTwoBoneIK(m_Shoulder, m_Elbow, m_Hand, position, pole);
	model.OrientBone(m_Elbow, m_Hand, Matrix::CreateFromQuaternion(rotation), m_Settings.forearmTwistShare);
	model.RefreshBones();
	// 銃は右手に付いているので、実際に動いた手首から置き直す(IK が届かなくても、手と銃がずれない)
	if (const Matrix* hand = model.GetNodeGlobal(m_Hand))
	{
		m_ItemFrame = handInGun.Invert() * (*hand);
	}

	// ---- 3. 左手: 同じように、銃から見た左手のまま銃についていく ----
	if (moveLeft)
	{
		Matrix(leftInGun * m_ItemFrame).Decompose(scale, rotation, position);
		model.ApplyTwoBoneIK(m_LeftShoulder, m_LeftElbow, m_LeftHand, position, leftPole);
		model.OrientBone(m_LeftElbow, m_LeftHand, Matrix::CreateFromQuaternion(rotation), m_Settings.forearmTwistShare);
		model.RefreshBones();
	}
}

void PlayerAnimator::SetReload(bool active, float progress, bool fromEmpty)
{
	if (active && !m_ReloadActive)
	{
		m_ReloadDropped = false; // 新しいリロードが始まった
	}
	m_ReloadActive = active;
	m_ReloadProgress = std::clamp(progress, 0.0f, 1.0f);
	m_ReloadFromEmpty = fromEmpty;
}

bool PlayerAnimator::GetMagazineFrame(Matrix& frame) const
{
	frame = m_MagazineFrame;
	return m_MagazineVisible;
}

bool PlayerAnimator::ConsumeMagazineDrop(Matrix& frame)
{
	if (!m_MagazineDropPending)
	{
		return false;
	}
	m_MagazineDropPending = false;
	frame = m_MagazineDropFrame;
	return true;
}

Matrix PlayerAnimator::LeftHandFrame(Vector3 finger, Vector3 palm, const Vector3& palmPoint) const
{
	// 目標の 3 本の軸(指・手のひら・その 2 つに直角な向き)と、手首の座標での同じ 3 本の軸。
	// 手首の行列(回転)= 手首の座標の軸を、目標の軸へ移す回転 = (手首の座標の軸)の転置 × 目標の軸
	finger.Normalize();
	palm -= finger * palm.Dot(finger);
	palm.Normalize();
	const Vector3 third = finger.Cross(palm);
	Vector3 localFinger = m_LeftFingerLocal;
	localFinger.Normalize();
	Vector3 localPalm = m_LeftPalmLocal - localFinger * m_LeftPalmLocal.Dot(localFinger);
	localPalm.Normalize();
	const Vector3 localThird = localFinger.Cross(localPalm);
	const Matrix target(
		finger.x, finger.y, finger.z, 0.0f,
		palm.x, palm.y, palm.z, 0.0f,
		third.x, third.y, third.z, 0.0f,
		0.0f, 0.0f, 0.0f, 1.0f);
	const Matrix local(
		localFinger.x, localFinger.y, localFinger.z, 0.0f,
		localPalm.x, localPalm.y, localPalm.z, 0.0f,
		localThird.x, localThird.y, localThird.z, 0.0f,
		0.0f, 0.0f, 0.0f, 1.0f);
	Matrix frame = local.Transpose() * target;
	// 手のひらの中心が palmPoint に来るように、手首の位置を決める
	frame.Translation(palmPoint - Vector3::TransformNormal(m_LeftPalmCenterLocal, frame));
	return frame;
}

void PlayerAnimator::ApplyReload(SkinnedModel& model, bool caught)
{
	// マガジンの見た目は、いつもは銃に差したまま
	m_MagazineFrame = m_ItemFrame;
	m_MagazineVisible = true;

	const Settings& s = m_Settings;
	const float weight = (m_ReloadActive && s.reloadMotion && !caught) ? m_GunWeight : 0.0f;
	if (weight < 0.001f || !m_HasGrip || !s.grip || !m_HasLeftGrip ||
		m_LeftShoulder < 0 || m_LeftElbow < 0 || m_LeftHand < 0)
	{
		return;
	}
	const Matrix* handNow = model.GetNodeGlobal(m_Hand);
	const Matrix* shoulderNow = model.GetNodeGlobal(m_Shoulder);
	const Matrix* elbowNow = model.GetNodeGlobal(m_Elbow);
	const Matrix* leftNow = model.GetNodeGlobal(m_LeftHand);
	const Matrix* leftShoulderNow = model.GetNodeGlobal(m_LeftShoulder);
	const Matrix* leftElbowNow = model.GetNodeGlobal(m_LeftElbow);
	if (handNow == nullptr || shoulderNow == nullptr || elbowNow == nullptr ||
		leftNow == nullptr || leftShoulderNow == nullptr || leftElbowNow == nullptr)
	{
		return;
	}

	// ---- 時間割(進み 0〜1)----
	const float p = m_ReloadProgress;
	const bool empty = m_ReloadFromEmpty;
	auto phase = [](float x, float from, float to)
	{
		if (to <= from)
		{
			return x >= to ? 1.0f : 0.0f;
		}
		const float t = std::clamp((x - from) / (to - from), 0.0f, 1.0f);
		return t * t * (3.0f - 2.0f * t); // 始めと終わりをなめらかに
	};
	// 手応え: at から width の間だけ、すばやく出てゆっくり戻る山(一番高い所でおよそ 1)
	auto impact = [](float x, float at, float width)
	{
		if (width <= 0.0f || x < at || x > at + width)
		{
			return 0.0f;
		}
		const float k = (x - at) / width;
		return std::sin(DirectX::XM_PI * k) * (1.0f - k) * 1.7f;
	};
	const float pouchStart = 0.05f;                  // 左手がポーチへ向かう
	const float pouchArrive = s.reloadGrabAt - 0.03f; // ポーチに着く
	const float pouchLeave = s.reloadGrabAt + 0.04f;  // マガジンを持って離れる
	const float insertStart = s.reloadInsertAt - 0.04f; // 差し込み口の下に着いて、勢いよく差し始める
	const float slideArrive = s.reloadRackAt - 0.08f;   // (空から)スライドの上に着く
	const float pullStart = s.reloadRackAt - 0.06f;     // (空から)スライドを引き始める
	const float returnStart = empty ? s.reloadRackAt + 0.02f : s.reloadInsertAt + 0.01f; // 両手持ちへ戻り始める
	const float returnEnd = empty ? s.reloadRackAt + 0.13f : s.reloadInsertAt + 0.17f;
	const float gunOutStart = empty ? s.reloadRackAt + 0.05f : s.reloadInsertAt + 0.12f; // 銃が元の構えへ戻り始める

	// 動かす前の左手(両手持ち。構えているならアニメーションの左手)を、銃から見た位置で覚えておく
	const Matrix gunBefore = m_ItemFrame;
	const Matrix gunInverse = gunBefore.Invert();
	const Matrix leftGripInGun = (*leftNow) * gunInverse;
	const Vector3 leftGripPole = leftElbowNow->Translation() - leftShoulderNow->Translation();

	// ---- 1. 上半身を少しかがめ、銃を胸の前へ引き寄せて傾ける(右腕の IK)----
	const float poseWeight = weight * phase(p, 0.0f, 0.15f) * (1.0f - phase(p, gunOutStart, 1.0f));
	if (poseWeight > 0.001f)
	{
		TwistChain(model, m_SpineNodes, 0.0f, -s.reloadSpinePitchDeg * kDegToRad * poseWeight);
		model.RefreshBones();
	}
	const Matrix* chest = m_ChestNode >= 0 ? model.GetNodeGlobal(m_ChestNode) : nullptr;
	if (poseWeight > 0.001f && chest != nullptr)
	{
		// 傾き(銃の座標で: 上を右へ倒す → 銃口を上へ → 銃口を内側へ)× キャラクターの向き
		const Matrix tilt =
			Matrix::CreateRotationZ(-s.reloadGunRollDeg * kDegToRad) *
			Matrix::CreateRotationX(-s.reloadGunPitchDeg * kDegToRad) *
			Matrix::CreateRotationY(s.reloadGunYawDeg * kDegToRad);
		const Matrix character(
			m_ModelRight.x, m_ModelRight.y, m_ModelRight.z, 0.0f,
			0.0f, 1.0f, 0.0f, 0.0f,
			m_ModelForward.x, m_ModelForward.y, m_ModelForward.z, 0.0f,
			0.0f, 0.0f, 0.0f, 1.0f);
		// 手応え(銃の座標で): マガジンを落とすときに払う / 押し込まれて上へ跳ねる / スライドが戻って前へ押し出される。
		// 回転は傾きの前に掛け、ずれは傾けた銃の上・前の向きへ足す
		const float flick = impact(p, s.reloadDropAt - 0.03f, s.reloadImpactLength);
		const float slap = impact(p, s.reloadInsertAt, s.reloadImpactLength);
		const float kick = empty ? impact(p, s.reloadRackAt, s.reloadImpactLength) : 0.0f;
		const Matrix jolt =
			Matrix::CreateRotationZ(-s.reloadFlickDeg * kDegToRad * flick) *
			Matrix::CreateRotationX((-s.reloadSlapPitchDeg * slap + s.reloadRackDipDeg * kick) * kDegToRad);
		Matrix reloadGun = jolt * tilt * character;
		reloadGun.Translation(chest->Translation() + ToModel(s.reloadGunOffset) +
			Vector3::TransformNormal(Vector3(0.0f, s.reloadSlapLift * slap, s.reloadRackKick * kick), tilt * character));

		Vector3 scale, fromPosition, toPosition;
		Quaternion fromRotation, toRotation;
		Matrix(gunBefore).Decompose(scale, fromRotation, fromPosition);
		reloadGun.Decompose(scale, toRotation, toPosition);
		Matrix gunAfter = Matrix::CreateFromQuaternion(Quaternion::Slerp(fromRotation, toRotation, poseWeight));
		gunAfter.Translation(Vector3::Lerp(fromPosition, toPosition, poseWeight));

		// 右手は銃を握ったまま: 手首 = 銃から見た手首 × 動いた後の銃(ApplyGunRecoil と同じ)
		const Matrix handInGun = (*handNow) * gunInverse;
		const Vector3 pole = elbowNow->Translation() - shoulderNow->Translation();
		Vector3 position;
		Quaternion rotation;
		Matrix(handInGun * gunAfter).Decompose(scale, rotation, position);
		model.ApplyTwoBoneIK(m_Shoulder, m_Elbow, m_Hand, position, pole);
		model.OrientBone(m_Elbow, m_Hand, Matrix::CreateFromQuaternion(rotation), s.forearmTwistShare);
		model.RefreshBones();
		if (const Matrix* hand = model.GetNodeGlobal(m_Hand))
		{
			m_ItemFrame = handInGun.Invert() * (*hand);
		}
		// 頭は銃の方を見る(下へ、少し右へ)
		TwistChain(model, m_HeadNodes, s.reloadHeadYawDeg * kDegToRad * poseWeight, -s.reloadHeadPitchDeg * kDegToRad * poseWeight);
	}
	const Matrix gun = m_ItemFrame;

	// ---- 2. 左手の目標(位置・向き・ひじを向ける方向)----
	struct Key
	{
		Vector3 position;
		Quaternion rotation;
		Vector3 pole;
	};
	auto keyOf = [](const Matrix& frame, const Vector3& pole)
	{
		Key key;
		Vector3 scale;
		Matrix(frame).Decompose(scale, key.rotation, key.position);
		key.pole = pole;
		return key;
	};
	auto mix = [](const Key& a, const Key& b, float t)
	{
		Key key;
		key.position = Vector3::Lerp(a.position, b.position, t);
		key.rotation = Quaternion::Slerp(a.rotation, b.rotation, t);
		key.pole = Vector3::Lerp(a.pole, b.pole, t);
		return key;
	};
	// 両手持ち: 銃から見た左手のまま、動いた銃についていく
	const Key grip = keyOf(leftGripInGun * gun, leftGripPole);
	// ポーチ: 左の腰の前。指を下へ、手のひらを体の方(後ろ・少し内側)へ向けてマガジンをつかむ
	Key pouch = grip;
	if (const Matrix* hips = m_HipsNode >= 0 ? model.GetNodeGlobal(m_HipsNode) : nullptr)
	{
		pouch = keyOf(LeftHandFrame(ToModel(Vector3(0.15f, -1.0f, 0.2f)), ToModel(Vector3(0.35f, 0.0f, -1.0f)),
			hips->Translation() + ToModel(s.reloadPouch)), ToModel(Vector3(-0.8f, -0.3f, -0.6f)));
	}
	// 差し込み: お手本の左手(手のひらを上にしてマガジンの底を支える)を、マガジンを抜く向きへ distance ずらす
	const float magTilt = s.reloadMagTiltDeg * kDegToRad;
	const Vector3 magOut(0.0f, -std::cos(magTilt), -std::sin(magTilt)); // 銃の座標で、マガジンを抜く向き
	auto insertKey = [&](float distance)
	{
		return keyOf(m_LeftHandInGun * Matrix::CreateTranslation(magOut * distance) * gun, ToModel(s.gunLeftPole));
	};
	// スライド: 手のひらを下にして上からつかむ(指は右へ)。distance だけ手前へ引く
	auto slideKey = [&](float distance)
	{
		const Vector3 grab = s.reloadSlideGrab - Vector3(0.0f, 0.0f, distance);
		return keyOf(LeftHandFrame(Vector3::TransformNormal(Vector3(1.0f, 0.0f, 0.3f), gun),
			Vector3::TransformNormal(Vector3(0.0f, -1.0f, 0.0f), gun),
			Vector3::Transform(grab, gun)), ToModel(Vector3(-0.8f, -0.4f, -0.4f)));
	};

	Key want = grip;
	if (p < pouchStart)
	{
		want = grip;
	}
	else if (p < pouchArrive)
	{
		want = mix(grip, pouch, phase(p, pouchStart, pouchArrive));
	}
	else if (p < pouchLeave)
	{
		want = pouch;
	}
	else if (p < insertStart)
	{
		want = mix(pouch, insertKey(s.reloadInsertDistance), phase(p, pouchLeave, insertStart));
	}
	else if (p < s.reloadInsertAt)
	{
		// 差し込む: マガジンと手が、差し込み口へまっすぐ、だんだん速く上がる(手のひらで叩き込む)
		const float t = std::clamp((p - insertStart) / (s.reloadInsertAt - insertStart), 0.0f, 1.0f);
		want = insertKey(s.reloadInsertDistance * (1.0f - t * t));
	}
	else if (!empty)
	{
		// 押し込んだ手は少し行き過ぎてから戻る
		const float push = -s.reloadSlapOvershoot * impact(p, s.reloadInsertAt, s.reloadImpactLength);
		want = mix(insertKey(push), grip, phase(p, returnStart, returnEnd));
	}
	else if (p < slideArrive)
	{
		const float push = -s.reloadSlapOvershoot * impact(p, s.reloadInsertAt, s.reloadImpactLength);
		want = mix(insertKey(push), slideKey(0.0f), phase(p, s.reloadInsertAt + 0.02f, slideArrive));
	}
	else if (p < s.reloadRackAt)
	{
		want = slideKey(s.reloadRackDistance * phase(p, pullStart, s.reloadRackAt));
	}
	else
	{
		want = mix(slideKey(s.reloadRackDistance), grip, phase(p, returnStart, returnEnd));
	}
	want = mix(grip, want, weight); // 持ち替えの途中は弱める

	// ---- 3. 左腕の IK と手首の向き ----
	model.ApplyTwoBoneIK(m_LeftShoulder, m_LeftElbow, m_LeftHand, want.position, want.pole);
	model.OrientBone(m_LeftElbow, m_LeftHand, Matrix::CreateFromQuaternion(want.rotation), s.forearmTwistShare);
	// マガジンを持っている間は、指でマガジンを握る(つかむ少し前に握り始め、差さりきったら離す)
	if (s.reloadMagFingers && m_LeftMagFingerRotations.size() == m_LeftFingerNodes.size())
	{
		const float hold = weight * phase(p, s.reloadGrabAt - 0.04f, s.reloadGrabAt) *
			(1.0f - phase(p, s.reloadInsertAt, s.reloadInsertAt + 0.05f));
		if (hold > 0.001f)
		{
			for (std::size_t i = 0; i < m_LeftFingerNodes.size(); ++i)
			{
				const Quaternion now = model.GetLocalRotation(m_LeftFingerNodes[i]);
				model.SetLocalRotation(m_LeftFingerNodes[i], Quaternion::Slerp(now, m_LeftMagFingerRotations[i], hold));
			}
		}
	}
	model.RefreshBones();

	// ---- 4. マガジン: 抜けたら落とし(Game へ知らせる)、つかんでから差さるまでは左手と一緒 ----
	if (p >= s.reloadDropAt && !m_ReloadDropped)
	{
		m_ReloadDropped = true;
		m_MagazineDropPending = true;
		m_MagazineDropFrame = gun;
	}
	if (p >= s.reloadDropAt && p < s.reloadGrabAt)
	{
		m_MagazineVisible = false;
	}
	else if (p >= s.reloadGrabAt && p < s.reloadInsertAt)
	{
		if (const Matrix* left = model.GetNodeGlobal(m_LeftHand))
		{
			// 左手が差し込み終わりの形(お手本)のとき、マガジンがちょうど差さった位置に来る関係:
			// マガジン = (銃から見たお手本の左手)の逆 × 今の左手
			m_MagazineFrame = m_LeftHandInGun.Invert() * (*left);
		}
	}
	else
	{
		m_MagazineFrame = gun;
	}
}

PlayerAnimator::ArmPose PlayerAnimator::AimedFlashlightPose(const ArmPose& base, float yaw, float pitch) const
{
	ArmPose pose = base;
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

void PlayerAnimator::TwistChain(SkinnedModel& model, const std::vector<int>& nodes, float yaw, float pitch, float roll) const
{
	if (nodes.empty())
	{
		return;
	}
	// 骨の数で等分して、根元から先へ少しずつ回す(1 本だけ大きく曲げると折れて見える)。
	// 上下はキャラクターの右を軸に(前 → 上へ起こす)、左右は真上を軸に回す。
	// 横はキャラクターの前を軸に回す(上 → 右へ倒すには、前を軸に -roll 回す)
	const float count = static_cast<float>(nodes.size());
	const Quaternion step =
		Quaternion::CreateFromAxisAngle(m_ModelForward, -roll / count) *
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
	m_RunWeight = 0.0f;
	m_Lean = 0.0f;
	m_Bank = 0.0f;
	m_HeadLift = 0.0f;
	m_CrouchWeight = 0.0f;
	m_CrouchMove = 0.0f;
	m_StandUpTime = -1.0f;
	m_WantedCrouch = false;
	m_CrouchingDown = false;
	m_WasCrouchState = false;
	m_Accel = 0.0f;
	m_HasLastMotion = false;
	m_HasSwingCenter = false;
	m_HasLeftSwingCenter = false;
	m_LightPosition = player.GetLightPosition();
	m_LightHand = EaseBetween(m_LightPosition, 0.0f, 1.0f);
	m_LightAttachAt = player.GetSettings().lightAttachAt;
	m_CurrentArm = GunBase();
	m_LightArm = FlashlightBase();
	m_GunWeight = gun ? 1.0f : 0.0f;
	m_SupportWeight = 1.0f;
	m_LookYaw = 0.0f;
	m_LookPitch = 0.0f;
	m_SpringReady = false; // ワープ・やり直しの直後に、ライトが前の向きから大きく振れて戻らないように
	m_Fear = 0.0f;
	m_FearSmoothed = 0.0f;
	m_AimWeight = 0.0f;
	m_GunAimYaw = 0.0f;
	m_GunAimPitch = 0.0f;
	m_Recoil.Reset();
	m_RecoilSide = 0.0f;
	m_ReloadActive = false;
	m_ReloadProgress = 0.0f;
	m_ReloadDropped = false;
	m_MagazineDropPending = false;
	m_MagazineVisible = true;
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

Vector3 PlayerAnimator::ToCharacter(const Vector3& model) const
{
	return Vector3(model.Dot(m_ModelRight), model.y, model.Dot(m_ModelForward));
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
	const Player::MoveState state = player.GetMoveState();
	const bool crouchState = state == Player::MoveState::Crouch || state == Player::MoveState::CrouchWalk;
	const bool enteredCrouch = !m_WasCrouchState && state == Player::MoveState::Crouch;
	m_WasCrouchState = crouchState;
	if (player.IsTurning() || player.IsAiming())
	{
		m_CrouchingDown = false; // 旋回・構えに切り替わったら、しゃがむアニメーションはやめる
	}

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
		// 歩幅を縮めた分だけ速く足を運ぶ(同じ速さで進んでも、足が床を滑らない)
		rate = RateFor(model, clip, speed) / std::clamp(m_Settings.crouchWalkStride, 0.3f, 1.5f);
		fade = kCrouchFadeSeconds;
		break;
	default: // Idle と Fall
		break;
	}
	// しゃがみから立ち上がっている間は、立つ形へゆっくり混ぜる(脚で押し上げる時間を見せる)
	if (m_StandUpTime >= 0.0f && clip != m_CrouchIdle && clip != m_CrouchWalk)
	{
		fade = m_Settings.standUpFadeSeconds;
	}

	// 立った所からしゃがむとき(止まったまま)は、しゃがむアニメーションを 1 回流してから、しゃがみの待機へ。
	// しゃがみ歩きへ移ったり、立ち上がったりしたら、そこでやめて普通に切り替える
	if (m_Settings.crouchDownMotion && m_StandToCrouch >= 0 && enteredCrouch)
	{
		m_CrouchingDown = true;
		model.Play(m_StandToCrouch, m_Settings.crouchDownFadeIn, false, true);
	}
	if (m_CrouchingDown)
	{
		if (state == Player::MoveState::Crouch && !model.IsFinished())
		{
			model.SetPlaybackRate(m_Settings.crouchDownRate);
			return;
		}
		m_CrouchingDown = false;
		fade = m_Settings.crouchDownFadeOut;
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
	DirectX::SimpleMath::Vector2 local(velocity.Dot(right), velocity.Dot(facing));
	// 立ち止まって向き直っているときは、足を踏み替える: 回る向き(右回りなら右)へ横歩きしているものとして混ぜる
	const float stepTurn = player.GetAimStepTurnSpeed();
	if (std::fabs(stepTurn) > 0.01f && local.Length() < m_Settings.aimStepMinSpeed)
	{
		const float stepSpeed = (std::max)(std::fabs(stepTurn) * m_Settings.aimStepRadius, m_Settings.aimStepMinSpeed);
		local = DirectX::SimpleMath::Vector2(std::copysign(stepSpeed, stepTurn), 0.0f);
	}
	const float speed = local.Length();
	// 構えて立つ ⇔ 歩く の割合: その向きへ構えたまま歩く速さで 1
	const float walkSpeed = speed > 0.01f
		? (std::max)(player.AimWalkSpeedToward(local / speed), 0.1f)
		: (std::max)(player.GetSettings().aimWalkSpeed, 0.1f);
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

// =============================================================================
// 歩き・走りの姿勢
//
// Mixamo の歩き・走りは背筋が伸びていて、のんびり見える。アニメーションの上から背骨を傾けて、
// 身構えて歩く・重い体で走る感じを足す。
//   1. 前傾: 歩くと少し、走るともっと前へ。首と頭は起こし直して、目線は前のまま
//   2. 動き出し・止まり: 速さの変わり方(加速度)で、動き出しは前へ、止まるときは後ろへ傾く
//      (体が遅れてついてくる = 重さ)
//   3. 曲がるとき: 曲がる速さ × 進む速さ(横向きの加速度)で、内側へ傾く
// 構えているときは構えの姿勢を崩さないよう、その分だけ弱める。
// =============================================================================
void PlayerAnimator::ApplyPosture(SkinnedModel& model, const Player& player, bool caught, float deltaTime)
{
	const float speed = player.GetHorizontalSpeed();
	const float yaw = player.GetTransform().rotation.y;
	// 姿勢を足す: 倒れていない・その場で旋回していない・構えていないとき
	const bool active = !caught && !player.IsTurning() && !player.IsAiming();
	const Player::MoveState state = player.GetMoveState();
	const bool running = active && state == Player::MoveState::Run;
	const float rate = SmoothFactor(m_Settings.postureRate, deltaTime);
	m_RunWeight += ((running ? 1.0f : 0.0f) - m_RunWeight) * rate;
	const bool crouching = active && (state == Player::MoveState::Crouch || state == Player::MoveState::CrouchWalk);
	m_CrouchWeight += ((crouching ? 1.0f : 0.0f) - m_CrouchWeight) * rate;

	// 加速度と曲がる速さ(前のフレームとの差から)
	float yawRate = 0.0f;
	if (m_HasLastMotion && deltaTime > 0.0f)
	{
		const float accel = (speed - m_LastSpeed) / deltaTime;
		m_Accel += (accel - m_Accel) * SmoothFactor(10.0f, deltaTime);
		yawRate = WrapAngle(yaw - m_LastYaw) / deltaTime;
	}
	m_LastSpeed = speed;
	m_LastYaw = yaw;
	m_HasLastMotion = true;

	float lean = 0.0f;     // + = 前へ傾ける(しゃがみは - で背中を起こす)
	float headLift = 0.0f; // + = 首と頭を起こす
	float bank = 0.0f;
	if (active && m_Settings.posture)
	{
		switch (state)
		{
		case Player::MoveState::Idle:
			lean = m_Settings.idleLeanDeg;
			headLift = lean * m_Settings.headLevelShare;
			break;
		case Player::MoveState::Walk:
			lean = m_Settings.walkLeanDeg;
			headLift = lean * m_Settings.headLevelShare;
			break;
		case Player::MoveState::Run:
			lean = m_Settings.runLeanDeg;
			headLift = lean * m_Settings.headLevelShare;
			break;
		case Player::MoveState::Crouch:
			lean = -m_Settings.crouchUprightDeg;
			headLift = m_Settings.crouchHeadUpDeg;
			break;
		case Player::MoveState::CrouchWalk:
			lean = -m_Settings.crouchWalkUprightDeg;
			headLift = m_Settings.crouchWalkHeadUpDeg;
			break;
		default:
			break;
		}
		// 銃を下げて構えているときは、もう少し前かがみ(いつでも撃てる、身構えた姿勢)
		if (state == Player::MoveState::Idle || state == Player::MoveState::Walk || state == Player::MoveState::Run)
		{
			const float gunLean = m_Settings.gunLeanDeg * m_GunWeight;
			lean += gunLean;
			headLift += gunLean * m_Settings.headLevelShare;
		}
		lean += std::clamp(m_Accel * m_Settings.accelLeanPerMps2, -m_Settings.accelLeanMaxDeg, m_Settings.accelLeanMaxDeg);
		// 横向きの加速度 = 曲がる速さ(ラジアン/秒)× 速さ。右へ曲がる(yaw が増える)ときは右へ傾く
		bank = std::clamp(yawRate * speed * m_Settings.turnBankPerMps2, -m_Settings.turnBankMaxDeg, m_Settings.turnBankMaxDeg);
	}
	m_Lean += (lean * kDegToRad - m_Lean) * rate;
	m_HeadLift += (headLift * kDegToRad - m_HeadLift) * rate;
	m_Bank += (bank * kDegToRad - m_Bank) * rate;
	// しゃがんで歩いている度合い(止まっているとき 0、しゃがみ歩きの速さで 1)
	const float crouchMove = std::clamp(speed / (std::max)(player.GetSettings().crouchSpeed, 0.1f), 0.0f, 1.0f);
	m_CrouchMove += (crouchMove - m_CrouchMove) * rate;
	if (caught)
	{
		return;
	}
	// しゃがみから立ち上がる動き(前へ倒して押し上げる角度・揺り戻し・ひざで受け止める深さ)
	float standLean = 0.0f;
	float standDip = 0.0f;
	UpdateStandUp(player, deltaTime, standLean, standDip);
	// しゃがみ: 腰を落として、ひざを深く曲げる(脚の向きを変えるので、背骨をひねる前に)
	if (m_Settings.posture)
	{
		// 腰の高さは止まっているとき・歩くときを混ぜる。足の位置・ひざの向きは止まっているときだけ
		// (しゃがみ歩きはアニメーションの足の運びのまま)
		const float drop = m_Settings.crouchHipDrop + (m_Settings.crouchWalkHipDrop - m_Settings.crouchHipDrop) * m_CrouchMove;
		const float still = m_CrouchWeight * (1.0f - m_CrouchMove);
		const float walk = m_CrouchWeight * m_CrouchMove;
		const Vector3 footOffset[2] = {
			m_Settings.crouchFootOffset[0] * still + m_Settings.crouchWalkFootOffset[0] * walk,
			m_Settings.crouchFootOffset[1] * still + m_Settings.crouchWalkFootOffset[1] * walk };
		const float footPitch[2] = {
			m_Settings.crouchFootPitchDeg[0] * kDegToRad * still, m_Settings.crouchFootPitchDeg[1] * kDegToRad * still };
		// しゃがみ歩きの腰の上下: 平均の高さより上なら下げ、下なら上げて、揺れを crouchWalkBobKeep の割合に抑える
		float bobDrop = 0.0f;
		if (const Matrix* hips = model.GetNodeGlobal(m_HipsNode))
		{
			const float height = ToCharacter(hips->Translation()).y;
			if (walk < 0.01f)
			{
				m_HipMean = height; // 歩いていない間は、今の高さから平均を取り直す
			}
			else
			{
				m_HipMean += (height - m_HipMean) * SmoothFactor(m_Settings.crouchWalkBobRate, deltaTime);
			}
			bobDrop = (height - m_HipMean) * (1.0f - m_Settings.crouchWalkBobKeep) * walk;
		}
		const float kneeForward = m_Settings.crouchKneeForward * still + m_Settings.crouchWalkKneeForward * walk;
		const float stride = 1.0f + (m_Settings.crouchWalkStride - 1.0f) * walk;
		ShapeLegs(model, drop * m_CrouchWeight + standDip + bobDrop, footOffset, footPitch, kneeForward, stride);
	}
	// 構えている間は弱める(構えの切り替えに合わせて、なめらかに)
	const float weight = 1.0f - m_AimWeight;
	TwistChain(model, m_SpineNodes, 0.0f, (-m_Lean - standLean) * weight, m_Bank * weight);
	// 頭: 前へ傾けた分を起こし(しゃがみは顔を上げ)、横の傾きも少し戻す(目線は水平に近いまま)
	TwistChain(model, m_HeadNodes, 0.0f, (m_HeadLift + standLean * m_Settings.standUpHeadShare) * weight,
		-m_Bank * 0.5f * weight);
}

// =============================================================================
// しゃがみから立ち上がる
//
// アニメーションを切り替えるだけだと、しゃがみの形から立つ形へまっすぐ混ざるので、ふわっと浮いて見える。
// 脚で床を押して立つ重さを、上半身と腰の動きで足す:
//   1. 立ち上がり始め(しゃがみボタンで「立ちたい」になった瞬間)から standUpLeanTime の間、
//      上半身を前へ倒して戻す(重心を足の上へ乗せ、そこから押し上げる)
//   2. 続く standUpSettleTime の間、少し後ろへ揺り戻し、腰を沈めてひざで受け止めてから落ち着く
// 角度はどれも sin の山 1 つで、始まりと終わりの速さが 0(急に動き出したり止まったりしない)。
// =============================================================================
void PlayerAnimator::UpdateStandUp(const Player& player, float deltaTime, float& lean, float& dip)
{
	lean = 0.0f;
	dip = 0.0f;
	const bool wantsCrouch = player.WantsCrouch();
	// しゃがんでいる所から「立ちたい」に変わったら、立ち上がり始め
	if (m_WantedCrouch && !wantsCrouch && m_CrouchWeight > 0.5f)
	{
		m_StandUpTime = 0.0f;
	}
	m_WantedCrouch = wantsCrouch;
	// もう一度しゃがんだ・頭がつかえて立てない・その場で旋回し始めた・構えたときはやめる
	if (wantsCrouch || player.IsStandBlocked() || player.IsTurning() || player.IsAiming() || !m_Settings.standUpMotion)
	{
		m_StandUpTime = -1.0f;
	}
	if (m_StandUpTime < 0.0f)
	{
		return;
	}

	const float leanTime = (std::max)(m_Settings.standUpLeanTime, 0.01f);
	const float settleTime = (std::max)(m_Settings.standUpSettleTime, 0.01f);
	const float t = m_StandUpTime;
	constexpr float kPi = 3.14159265f;
	if (t < leanTime)
	{
		// 1. 前へ倒して押し上げる
		lean = m_Settings.standUpLeanDeg * kDegToRad * std::sin(kPi * t / leanTime);
	}
	else if (t < leanTime + settleTime)
	{
		// 2. 後ろへ揺り戻して、ひざで受け止める
		const float shape = std::sin(kPi * (t - leanTime) / settleTime);
		lean = -m_Settings.standUpSettleDeg * kDegToRad * shape;
		dip = m_Settings.standUpDip * shape;
	}
	m_StandUpTime += deltaTime;
	if (m_StandUpTime >= leanTime + settleTime)
	{
		m_StandUpTime = -1.0f;
	}
}

// =============================================================================
// しゃがみで腰を落とす
//
// Mixamo のしゃがみは腰が高く、浅いしゃがみに見える。腰を下げると脚ごと下がって足が床に埋まるので、
//   1. 下げる前の足首の位置と向き、ひざの曲がる向きを覚える
//   2. 腰(Hips)を下げる(上半身と脚が一緒に下がる)
//   3. 脚を 2 本の骨の IK で、覚えた足首の位置へ伸ばし直す(ひざが深く曲がる)。足首の向きも元に戻す
// 足は床に着いたまま、滑りもしない(足首の位置はアニメーションのまま)。
// =============================================================================
void PlayerAnimator::LowerHips(SkinnedModel& model, float drop)
{
	const Vector3 noOffset[2] = { Vector3::Zero, Vector3::Zero };
	const float noPitch[2] = { 0.0f, 0.0f };
	ShapeLegs(model, drop, noOffset, noPitch, 0.0f);
}

// 腰を落とすのと同じ手順で、足首の位置・つま先の向き・ひざの向きも変える
// (覚えた足首の位置と向きに、ずらす分を足してから、脚を IK で伸ばし直す)
void PlayerAnimator::ShapeLegs(SkinnedModel& model, float drop, const Vector3 footOffset[2], const float footPitch[2], float kneeForward, float strideScale)
{
	const bool moveFeet = footOffset[0].LengthSquared() + footOffset[1].LengthSquared() > 0.01f ||
		std::fabs(footPitch[0]) + std::fabs(footPitch[1]) > 0.001f || std::fabs(strideScale - 1.0f) > 0.001f;
	const Matrix* hips = model.GetNodeGlobal(m_HipsNode);
	const Vector3 hipsPosition = hips != nullptr ? hips->Translation() : Vector3::Zero;
	if ((std::fabs(drop) < 0.05f && !moveFeet && kneeForward < 0.001f) || m_HipsNode < 0)
	{
		return;
	}
	// ---- 1. 下げる前の足首とひざ ----
	Vector3 footPosition[2];
	Matrix footRotation[2];
	Vector3 kneePole[2];
	bool valid[2] = { false, false };
	for (int side = 0; side < 2; ++side)
	{
		const LegNodes& leg = m_Legs[side];
		const Matrix* hip = leg.upper >= 0 ? model.GetNodeGlobal(leg.upper) : nullptr;
		const Matrix* knee = leg.lower >= 0 ? model.GetNodeGlobal(leg.lower) : nullptr;
		const Matrix* foot = leg.foot >= 0 ? model.GetNodeGlobal(leg.foot) : nullptr;
		if (hip == nullptr || knee == nullptr || foot == nullptr)
		{
			continue;
		}
		Vector3 scale;
		Quaternion rotation;
		Matrix(*foot).Decompose(scale, rotation, footPosition[side]);
		footRotation[side] = Matrix::CreateFromQuaternion(rotation);
		// ひざを曲げる向き = 今のひざの向き。脚がほぼまっすぐでも決まるよう、前を少し足す。
		// kneeForward の割合だけ、真正面(開いたひざを閉じる)へ寄せる
		Vector3 current = (knee->Translation() - hip->Translation()) + m_ModelForward * 10.0f;
		const float length = current.Length();
		kneePole[side] = Vector3::Lerp(current, m_ModelForward * length, std::clamp(kneeForward, 0.0f, 1.0f));
		// 歩幅を縮める: 腰から見た足首の前後の位置を strideScale 倍に
		const float along = (footPosition[side] - hipsPosition).Dot(m_ModelForward);
		footPosition[side] += m_ModelForward * (along * (strideScale - 1.0f));
		// 足首をずらし、つま先を下げる(キャラクターの右を軸に回す)
		footPosition[side] += ToModel(footOffset[side]);
		if (std::fabs(footPitch[side]) > 0.0001f)
		{
			footRotation[side] *= Matrix::CreateFromAxisAngle(m_ModelRight, footPitch[side]);
		}
		valid[side] = true;
	}
	// ---- 2. 腰を下げる ----
	if (std::fabs(drop) >= 0.05f)
	{
		model.MoveNodeInModel(m_HipsNode, ToModel(Vector3(0.0f, -drop, 0.0f)));
	}
	// ---- 3. 足首を元の位置・向きへ(ずらす分を足して)----
	for (int side = 0; side < 2; ++side)
	{
		if (!valid[side])
		{
			continue;
		}
		const LegNodes& leg = m_Legs[side];
		model.ApplyTwoBoneIK(leg.upper, leg.lower, leg.foot, footPosition[side], kneePole[side]);
		model.OrientBone(leg.lower, leg.foot, footRotation[side], 0.0f);
	}
	model.RefreshBones();
}

void PlayerAnimator::TuckRightArm(SkinnedModel& model, bool caught)
{
	// 銃を持っている間は右腕を IK で動かすので、引き寄せるのは銃をしまっているとき(空いた右腕)だけ
	if (caught || !m_Settings.posture)
	{
		return;
	}
	// 空いた右手の指を軽く握る(しゃがみのアニメーションは手を開いた「パー」なので)。
	// 指がまっすぐの形 → 銃のグリップを握る形 の間を crouchRightHandCurl で取った形へ、しゃがんでいる度合いで寄せる
	const float curlWeight = m_CrouchWeight * (1.0f - m_GunWeight);
	if (m_Settings.grip && curlWeight > 0.001f && m_FingerBindRotations.size() == m_FingerNodes.size())
	{
		for (std::size_t i = 0; i < m_FingerNodes.size(); ++i)
		{
			const Quaternion relaxed = Quaternion::Slerp(m_FingerBindRotations[i], m_FingerRotations[i], m_Settings.crouchRightHandCurl);
			const Quaternion now = model.GetLocalRotation(m_FingerNodes[i]);
			model.SetLocalRotation(m_FingerNodes[i], Quaternion::Slerp(now, relaxed, curlWeight));
		}
		model.RefreshBones();
	}
	const float weight = m_CrouchWeight * m_Settings.crouchRightArmWeight * (1.0f - m_GunWeight);
	if (weight < 0.001f)
	{
		return;
	}
	const Matrix* shoulder = model.GetNodeGlobal(m_Shoulder);
	const Matrix* elbow = model.GetNodeGlobal(m_Elbow);
	const Matrix* hand = model.GetNodeGlobal(m_Hand);
	if (shoulder == nullptr || elbow == nullptr || hand == nullptr)
	{
		return;
	}
	// アニメーションの手首の位置・ひじの向きと、引き寄せた形を weight で混ぜる
	// (少しだけ混ぜるときも、ひじが急に別の向きへ曲がらないように)
	const Vector3 from = shoulder->Translation();
	const Vector3 tucked = Vector3::Lerp(m_Settings.crouchRightArm.hand, m_Settings.crouchWalkRightHand, m_CrouchMove);
	const Vector3 target = Vector3::Lerp(hand->Translation(), from + ToModel(tucked), weight);
	const Vector3 pole = Vector3::Lerp(elbow->Translation() - from, ToModel(m_Settings.crouchRightArm.pole), weight);
	model.ApplyTwoBoneIK(m_Shoulder, m_Elbow, m_Hand, target, pole);
}

Vector3 PlayerAnimator::MeasureArmSwing(const SkinnedModel& model, int shoulderNode, int handNode,
	Vector3& center, bool& hasCenter, float deltaTime) const
{
	// アニメーションのままの手首の位置(肩から、キャラクターから見た向き)
	const Matrix* shoulder = shoulderNode >= 0 ? model.GetNodeGlobal(shoulderNode) : nullptr;
	const Matrix* hand = handNode >= 0 ? model.GetNodeGlobal(handNode) : nullptr;
	if (shoulder == nullptr || hand == nullptr)
	{
		return Vector3(0.0f, 0.0f, 0.0f);
	}
	const Vector3 offset = hand->Translation() - shoulder->Translation();
	const Vector3 local(offset.Dot(m_ModelRight), offset.y, offset.Dot(m_ModelForward));
	// ならした位置(1 歩より長い時間でならす)からのずれ = 腕の振り
	if (!hasCenter)
	{
		center = local;
		hasCenter = true;
	}
	center += (local - center) * SmoothFactor(2.0f, deltaTime);
	return local - center;
}

// =============================================================================
// ペンライトを持つ左手首の自然な形から、光の向きを決める
//
// ライトを肩の高さへ上げて照らすとき、人は前腕を立て、アイスピック持ち(レンズは小指側、親指はお尻のスイッチ)で
// こぶしを顔の横に構える。手のひらは顔の方(内側)を向き、手首はねじらない。
// そこで、前腕に対する手の置き方(ひねり・曲げ)を先に決め、そのとき握ったペンライトがどちらを向くかを求める:
//   1. 肩から見た手首の位置とひじの向きで、2 本の骨の IK と同じ計算をして、ひじの位置と前腕の向きを出す
//   2. 前腕の先に、手のひらを内側(キャラクターの右)へ向けた左手を置く。
//      親指 = 前腕 × 手のひら(前腕を立てていれば後ろ、前へ出していれば上)。
//      そこから、ひねり(手のひらを下へ)→ 小指側への曲げ → 手のひら側への曲げ の順に回す
//   3. ペンライトは握りこぶしの穴に、親指側 → 小指側の向きで通す(レンズは小指側から出る)。
//      flashlightGripTiltDeg だけ指の向きの方へ倒す
// 照らす向きへは、この形を肩を中心に腕ごと回す(AimedFlashlightPose)ので、どこを照らしても
// 手首の形は変わらない。(光の向きを先に決めて手首を合わせると、手首が大きく曲がったり、
// 手のひらが上を向いたりする)
// =============================================================================
PlayerAnimator::ArmPose PlayerAnimator::LeftLightPose(ArmPose pose) const
{
	// ---- 1. ひじの位置と前腕の向き(左肩 = 原点、キャラクターから見た向き)----
	const float upper = m_LeftUpperArmLength;
	const float lower = m_LeftLowerArmLength;
	float distance = pose.hand.Length();
	if (distance < 0.001f)
	{
		return pose;
	}
	const Vector3 toHand = pose.hand / distance;
	// 届かない・近すぎるときは、IK と同じく伸ばしきる・曲げきる
	distance = std::clamp(distance, std::fabs(upper - lower) + 0.1f, upper + lower - 0.1f);
	const float along = (upper * upper - lower * lower + distance * distance) / (2.0f * distance);
	const float height = std::sqrt((std::max)(upper * upper - along * along, 0.0f));
	Vector3 bend = pose.pole - toHand * pose.pole.Dot(toHand); // ひじを出す向き(肩 → 手首の線に直角)
	if (bend.LengthSquared() < 0.000001f)
	{
		return pose;
	}
	bend.Normalize();
	const Vector3 elbow = toHand * along + bend * height;
	Vector3 forearm = toHand * distance - elbow;
	forearm.Normalize();

	// ---- 2. 前腕の先に左手を置く ----
	// 手のひら = 内側(キャラクターの右)を前腕に直角にしたもの。
	// 親指(握りこぶしの穴の、小指 → 人差し指の向き)= 前腕 × 手のひら
	Vector3 palm = Vector3(1.0f, 0.0f, 0.0f) - forearm * forearm.x;
	if (palm.LengthSquared() < 0.000001f)
	{
		return pose; // 前腕が真横を向いている
	}
	palm.Normalize();
	Vector3 thumb = forearm.Cross(palm);
	thumb.Normalize();
	const float roll = m_Settings.lightWristRollDeg * kDegToRad;
	const float ulnar = m_Settings.lightWristUlnarDeg * kDegToRad;
	const float flex = m_Settings.lightWristFlexDeg * kDegToRad;
	// ひねり: 親指を手のひらの側へ倒す(90 度で手のひらが真下)
	const Vector3 rolledThumb = thumb * std::cos(roll) + palm * std::sin(roll);
	palm = palm * std::cos(roll) - thumb * std::sin(roll);
	thumb = rolledThumb;
	// 小指側へ曲げる: 手の指す向きを、親指と反対の側へ倒す
	Vector3 point = forearm * std::cos(ulnar) - thumb * std::sin(ulnar);
	thumb = thumb * std::cos(ulnar) + forearm * std::sin(ulnar);
	// 手のひら側へ曲げる(穴の向きは変わらない)
	point = point * std::cos(flex) + palm * std::sin(flex);
	point.Normalize();
	thumb -= point * thumb.Dot(point);
	thumb.Normalize();

	// ---- 3. ペンライトの向き = 穴を親指側 → 小指側へ(を指の向きの方へ倒したもの)。上 = それに直角で、指の側 ----
	const float tilt = m_Settings.flashlightGripTiltDeg * kDegToRad;
	pose.aim = -thumb * std::cos(tilt) + point * std::sin(tilt);
	pose.up = thumb * std::sin(tilt) + point * std::cos(tilt);
	return pose;
}

void PlayerAnimator::LeftHandFromLight(const ArmPose& pose, Vector3& point, Vector3& palm) const
{
	// LeftLightPose の 3 の逆: aim = -穴 cos + 指 sin、up = 穴 sin + 指 cos  →  指 = aim sin + up cos、穴 = -aim cos + up sin
	Vector3 aim = pose.aim;
	aim.Normalize();
	Vector3 up = pose.up - aim * pose.up.Dot(aim);
	up.Normalize();
	const float tilt = m_Settings.flashlightGripTiltDeg * kDegToRad;
	point = aim * std::sin(tilt) + up * std::cos(tilt);
	const Vector3 thumb = -aim * std::cos(tilt) + up * std::sin(tilt);
	palm = thumb.Cross(point); // 左手の手のひら(LeftLightPose の 2 と同じ向き)
}

void PlayerAnimator::LightHoldTarget(const Vector3& shoulderPosition, const Vector3& leftSwing,
	Vector3& position, Matrix& rotation) const
{
	// 位置: 肩 + 手の位置(アニメーションの腕の振りを少し残す)
	const float swingShare = m_Settings.lightSwingWalk + (m_Settings.lightSwingRun - m_Settings.lightSwingWalk) * m_RunWeight;
	position = shoulderPosition + ToModel(m_LightArm.hand + leftSwing * swingShare);
	// 向き: ペンライトの向きから、手の指す向きと手のひらの向きを戻して、左手をその向きに置く
	Vector3 point;
	Vector3 palm;
	LeftHandFromLight(m_LightArm, point, palm);
	rotation = LeftHandFrame(ToModel(point), ToModel(palm), Vector3::Zero);
	rotation.Translation(Vector3::Zero);
}

void PlayerAnimator::HoldLightInLeftHand(SkinnedModel& model, bool caught, const Vector3& leftSwing)
{
	// ペンライトを左手に持ちきっているときだけ(出し入れの途中は ApplyLightSwap、しまっている間は左手は空いている)
	if (m_LeftShoulder < 0 || m_LeftElbow < 0 || m_LeftHand < 0 || !m_HasLeftGrip || m_LightPosition < 0.999f)
	{
		return;
	}
	const bool fist = m_Settings.grip && m_LeftLightFingerRotations.size() == m_LeftFingerNodes.size();
	if (caught)
	{
		// 倒れるときは腕はアニメーションのまま。ペンライトは握ったまま
		if (fist)
		{
			for (std::size_t i = 0; i < m_LeftFingerNodes.size(); ++i)
			{
				model.SetLocalRotation(m_LeftFingerNodes[i], m_LeftLightFingerRotations[i]);
			}
			model.RefreshBones();
		}
		return;
	}
	// 左腕はいつもペンライトを持つ形にする(構えているときは、この後 SupportGunWithLeftHand で
	// こぶしを右手の下へ動かす。そのときもこの形から混ぜるので、指は握ったまま)
	const Matrix* shoulder = model.GetNodeGlobal(m_LeftShoulder);
	if (shoulder == nullptr)
	{
		return;
	}
	Vector3 target;
	Matrix rotation;
	LightHoldTarget(shoulder->Translation(), leftSwing, target, rotation);
	// 1. 手首の位置を IK で決める
	model.ApplyTwoBoneIK(m_LeftShoulder, m_LeftElbow, m_LeftHand, target, ToModel(m_LightArm.pole));
	// 2. 手首の向き
	if (m_Settings.grip)
	{
		model.OrientBone(m_LeftElbow, m_LeftHand, rotation, m_Settings.forearmTwistShare);
	}
	// 3. 指でペンライトをしっかり握る
	if (fist)
	{
		for (std::size_t i = 0; i < m_LeftFingerNodes.size(); ++i)
		{
			model.SetLocalRotation(m_LeftFingerNodes[i], m_LeftLightFingerRotations[i]);
		}
	}
	model.RefreshBones();
}

// =============================================================================
// ペンライトを胸のポーチから出す・しまう(進み 0 = ポーチ、1 = 左手に持っている)
//
// 左手首の通る所(キー):
//   今の左手(空いた手。銃を両手で持っていれば銃に添えた手)
//     → ポーチのペンライトを握る手(ポーチのペンライト × 左手首から見たペンライトの逆。lightAttachAt でここに着く)
//     → ペンライトを持つ形(肩の高さ)
// キーの間は、位置・回転・ひじの向きをなめらかに混ぜ、IK で腕を伸ばす。
// 指はポーチに着く少し前から握り始め、そこから先は握ったまま。
// ペンライトは lightAttachAt より前はポーチ、後は左手にある(UpdateLightFrame)ので、
// 握る手とポーチのペンライトが重なった所で持ち替わり、跳ばない。
// =============================================================================
void PlayerAnimator::ApplyLightSwap(SkinnedModel& model, const Vector3& leftSwing)
{
	const float p = m_LightPosition;
	if (p <= 0.001f || p >= 0.999f || m_LeftShoulder < 0 || m_LeftElbow < 0 || m_LeftHand < 0 || !m_HasLeftGrip)
	{
		return;
	}
	const Matrix* shoulder = model.GetNodeGlobal(m_LeftShoulder);
	const Matrix* elbow = model.GetNodeGlobal(m_LeftElbow);
	const Matrix* hand = model.GetNodeGlobal(m_LeftHand);
	if (shoulder == nullptr || elbow == nullptr || hand == nullptr)
	{
		return;
	}
	const Vector3 shoulderPosition = shoulder->Translation();
	Vector3 scale;

	// ---- キー ----
	Vector3 restPosition;
	Quaternion restRotation;
	Matrix(*hand).Decompose(scale, restRotation, restPosition);
	Vector3 restPole = elbow->Translation() - shoulderPosition;
	restPole.Normalize();

	Vector3 pouchPosition;
	Quaternion pouchRotation;
	Matrix(LightInLeftHand().Invert() * m_PouchFrame).Decompose(scale, pouchRotation, pouchPosition);
	Vector3 pouchPole = ToModel(m_Settings.lightPouchPole);
	pouchPole.Normalize();

	Vector3 heldPosition;
	Matrix heldMatrix;
	LightHoldTarget(shoulderPosition, leftSwing, heldPosition, heldMatrix);
	Vector3 heldUnused;
	Quaternion heldRotation;
	heldMatrix.Decompose(scale, heldRotation, heldUnused);
	Vector3 heldPole = ToModel(m_LightArm.pole);
	heldPole.Normalize();

	// ---- 進みに合わせて混ぜる ----
	const float attachAt = std::clamp(m_LightAttachAt, 0.05f, 0.95f);
	Vector3 position;
	Quaternion rotation;
	Vector3 pole;
	if (p <= attachAt)
	{
		const float t = EaseBetween(p, 0.0f, attachAt);
		position = Vector3::Lerp(restPosition, pouchPosition, t);
		rotation = Quaternion::Slerp(restRotation, pouchRotation, t);
		pole = Vector3::Lerp(restPole, pouchPole, t);
	}
	else
	{
		const float t = EaseBetween(p, attachAt, 1.0f);
		position = Vector3::Lerp(pouchPosition, heldPosition, t);
		rotation = Quaternion::Slerp(pouchRotation, heldRotation, t);
		pole = Vector3::Lerp(pouchPole, heldPole, t);
	}
	model.ApplyTwoBoneIK(m_LeftShoulder, m_LeftElbow, m_LeftHand, position, pole);
	model.OrientBone(m_LeftElbow, m_LeftHand, Matrix::CreateFromQuaternion(rotation), m_Settings.forearmTwistShare);

	// ---- 指: ポーチに着く少し前から握る ----
	if (m_Settings.grip && m_LeftLightFingerRotations.size() == m_LeftFingerNodes.size())
	{
		const float close = EaseBetween(p, attachAt * 0.6f, attachAt);
		for (std::size_t i = 0; i < m_LeftFingerNodes.size(); ++i)
		{
			const Quaternion now = model.GetLocalRotation(m_LeftFingerNodes[i]);
			model.SetLocalRotation(m_LeftFingerNodes[i], Quaternion::Slerp(now, m_LeftLightFingerRotations[i], close));
		}
	}
	model.RefreshBones();
}

// =============================================================================
// ペンライトの座標(左手の骨から)
//
// ペンライトはいつも同じ持ち方(アイスピック持ち)で左手に固定する:
//   位置 = 握りこぶしの穴の真ん中(指を握る形にした親指以外の指の骨の平均。LoadGrip で左手首の座標で覚えておく)
//   向き = 穴を親指側 → 小指側へ通す向き(を指の向きの方へ flashlightGripTiltDeg 倒したもの)。LeftLightPose と同じ
// 持ち方が変わらないので、ライトだけを持つとき・銃の下に添えるとき・リロードで左手が動くときも、
// ペンライトはこぶしの中にあり、光は手と一緒に動く。
// =============================================================================
Matrix PlayerAnimator::LightInLeftHand() const
{
	// 手首の座標で見た、指の向き・手のひらの向き・握りこぶしの穴の向き(LeftHandFrame と同じ 3 本)
	Vector3 finger = m_LeftFingerLocal;
	finger.Normalize();
	Vector3 palm = m_LeftPalmLocal - finger * m_LeftPalmLocal.Dot(finger);
	palm.Normalize();
	const Vector3 across = finger.Cross(palm); // 小指 → 人差し指(親指の側)
	const float tilt = m_Settings.flashlightGripTiltDeg * kDegToRad;
	Vector3 forward = -across * std::cos(tilt) + finger * std::sin(tilt);
	forward.Normalize();
	Vector3 up = across * std::sin(tilt) + finger * std::cos(tilt);
	up -= forward * up.Dot(forward);
	up.Normalize();
	const Vector3 right = up.Cross(forward);
	return Matrix(
		right.x, right.y, right.z, 0.0f,
		up.x, up.y, up.z, 0.0f,
		forward.x, forward.y, forward.z, 0.0f,
		m_LeftRingCenterLocal.x, m_LeftRingCenterLocal.y, m_LeftRingCenterLocal.z, 1.0f);
}

void PlayerAnimator::UpdateLightFrame(const SkinnedModel& model)
{
	// ポーチから抜く前(しまった後)は、胸のポーチ
	if (m_LightPosition <= m_LightAttachAt)
	{
		m_LightFrame = m_PouchFrame;
		return;
	}
	const Matrix* hand = m_LeftHand >= 0 ? model.GetNodeGlobal(m_LeftHand) : nullptr;
	if (hand == nullptr || !m_HasLeftGrip)
	{
		return;
	}
	// 手首の回転と位置だけ(大きさは使わない)
	Vector3 scale, position;
	Quaternion rotation;
	Matrix(*hand).Decompose(scale, rotation, position);
	Matrix wrist = Matrix::CreateFromQuaternion(rotation);
	wrist.Translation(position);
	m_LightFrame = LightInLeftHand() * wrist;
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

	// アニメーションの両腕の振り(背骨や腕を動かす前に測る)
	const Vector3 armSwing = MeasureArmSwing(model, m_Shoulder, m_Hand, m_SwingCenter, m_HasSwingCenter, deltaTime);
	const Vector3 leftSwing = MeasureArmSwing(model, m_LeftShoulder, m_LeftHand, m_LeftSwingCenter, m_HasLeftSwingCenter, deltaTime);
	// 上腕と前腕の長さ(ペンライトを持つ腕の形を求めるのに使う)
	auto measureArm = [&model](int shoulderNode, int elbowNode, int handNode, float& upperLength, float& lowerLength)
	{
		const Matrix* shoulder = shoulderNode >= 0 ? model.GetNodeGlobal(shoulderNode) : nullptr;
		const Matrix* elbow = elbowNode >= 0 ? model.GetNodeGlobal(elbowNode) : nullptr;
		const Matrix* hand = handNode >= 0 ? model.GetNodeGlobal(handNode) : nullptr;
		if (shoulder != nullptr && elbow != nullptr && hand != nullptr)
		{
			upperLength = (elbow->Translation() - shoulder->Translation()).Length();
			lowerLength = (hand->Translation() - elbow->Translation()).Length();
		}
	};
	measureArm(m_Shoulder, m_Elbow, m_Hand, m_UpperArmLength, m_LowerArmLength);
	measureArm(m_LeftShoulder, m_LeftElbow, m_LeftHand, m_LeftUpperArmLength, m_LeftLowerArmLength);
	// 歩き・走りの姿勢(背骨を傾ける。肩の位置が変わるので、腕の IK より先に)
	ApplyPosture(model, player, caught, deltaTime);
	TuckRightArm(model, caught);

	// ---- 腕の形: 少しずつ目標の形へ近づける ----
	//   左腕: ペンライトはカメラの見ている所を照らす形(走るときは手を体に引きつけ、走る先を照らす)
	//   右腕: 銃のいつもの下げた形(銃をしまっている間は使わない)
	const bool holdingGun = player.GetEquipment() == Player::Equipment::Gun;
	// ペンライトの出し入れの進み(0 = 胸のポーチ、1 = 左手)。左手に持っている度合いで、銃の持ち方(片手・両手)を混ぜる
	m_LightPosition = player.GetLightPosition();
	m_LightHand = EaseBetween(m_LightPosition, 0.0f, 1.0f);
	m_LightAttachAt = player.GetSettings().lightAttachAt;
	const ArmPose lightBase = FlashlightBase();
	float baseYaw = 0.0f;
	float basePitch = 0.0f;
	YawPitchOf(lightBase.aim, baseYaw, basePitch);
	float aimYaw = baseYaw;
	float aimPitch = basePitch;
	const float yawLimit = (m_Settings.aimYawLimitDeg +
		(m_Settings.runAimYawLimitDeg - m_Settings.aimYawLimitDeg) * m_RunWeight) * kDegToRad;
	// ペンライトをカメラの見ている所へ向けるのは、銃をしまっているときと、片手で銃を持っているとき
	// (構えている間は、左手を銃に添えるので向けない。上半身は銃口を狙う所へ向ける)
	// (しまっている間・出し入れの途中は向けない)
	const bool lightFree = m_LightPosition >= 0.999f &&
		(!holdingGun || (m_Settings.gunOneHandedWithLight && !player.IsAiming()));
	const bool aiming = lightFree && AimAngles(model, yawLimit, aimYaw, aimPitch);

	// ---- ライトの遅れ(ばね)と手ぶれ ----
	// 光は手に持ったペンライトのレンズから出るので、光ではなく腕を向ける角度に手を加える
	// (手・ライト・光・上半身のひねりが、全部一緒に動く)。
	// 1. 向けたい角度を、臨界減衰のばね(行き過ぎず、いちばん速く落ち着く)で追いかける
	if (!m_SpringReady)
	{
		m_SpringYaw = aimYaw;
		m_SpringPitch = aimPitch;
		m_SpringYawVel = 0.0f;
		m_SpringPitchVel = 0.0f;
		m_SpringReady = true;
	}
	{
		const float k = (std::min)(m_Settings.lightSpringStiffness, 40.0f);
		auto spring = [k, deltaTime](float target, float& value, float& velocity)
		{
			velocity += ((target - value) * (k * k) - velocity * (2.0f * k)) * deltaTime;
			value += velocity * deltaTime;
		};
		spring(aimYaw, m_SpringYaw, m_SpringYawVel);
		spring(aimPitch, m_SpringPitch, m_SpringPitchVel);
		aimYaw = m_SpringYaw;
		aimPitch = m_SpringPitch;
	}
	// 2. 手ぶれ: 周波数がそろわない sin を 3 つ足す(くり返しに見えない、ふらふらした動き)。
	//    走ると大きく、敵が近いほど大きくなる
	m_FearSmoothed += (m_Fear - m_FearSmoothed) * SmoothFactor(m_Settings.fearRate, deltaTime);
	m_TremorTime += deltaTime * m_Settings.tremorSpeed;
	if (lightFree)
	{
		const float t = m_TremorTime;
		const float shakeYaw = std::sin(t * 1.7f) * 0.5f + std::sin(t * 4.3f + 1.3f) * 0.3f + std::sin(t * 9.1f + 2.1f) * 0.2f;
		const float shakePitch = std::sin(t * 2.3f + 0.7f) * 0.5f + std::sin(t * 5.9f + 2.9f) * 0.3f + std::sin(t * 11.3f) * 0.2f;
		float amountDeg = m_Settings.tremorIdleDeg + (m_Settings.tremorRunDeg - m_Settings.tremorIdleDeg) * m_RunWeight;
		amountDeg += m_Settings.tremorFearDeg * m_FearSmoothed;
		aimYaw += shakeYaw * amountDeg * kDegToRad;
		aimPitch += shakePitch * amountDeg * kDegToRad;
	}
	const ArmPose lightWanted = AimedFlashlightPose(lightBase, aimYaw, aimPitch);
	const ArmPose gunWanted = GunBase();
	if (!m_ArmInitialized)
	{
		m_CurrentArm = gunWanted;
		m_LightArm = lightWanted;
		m_GunWeight = holdingGun ? 1.0f : 0.0f;
		m_ArmInitialized = true;
	}
	const float blend = SmoothFactor(m_Settings.armBlendRate, deltaTime);
	m_CurrentArm = LerpArm(m_CurrentArm, gunWanted, blend);
	m_LightArm = LerpArm(m_LightArm, lightWanted, blend);
	m_GunWeight += ((holdingGun ? 1.0f : 0.0f) - m_GunWeight) * blend;
	// 出し入れの途中(ApplySwap で右腕を動かす): 銃を持っている度合いは出し入れの進みに合わせ、
	// 左手は終わり際に添える
	m_SupportWeight = 1.0f;
	if (player.IsSwapping() && m_Settings.swapMotion && !caught)
	{
		const float s = player.GetSwapPosition();
		m_GunWeight = EaseBetween(s, player.GetSettings().swapGunAt, 1.0f);
		m_SupportWeight = EaseBetween(s, m_Settings.swapSupportStart, 1.0f);
		m_CurrentArm = gunWanted;
	}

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
	// 構えている間は速く合わせ続け、銃口を照準に吸い付かせる(下ろすときは構えと同じ速さで戻す)
	const float track = gunAim ? SmoothFactor(m_Settings.gunAimTrackRate, deltaTime) : aimBlend;
	m_GunAimYaw += (correctionYaw - m_GunAimYaw) * track;
	m_GunAimPitch += (correctionPitch - m_GunAimPitch) * track;
	if (!caught && m_AimWeight > 0.001f)
	{
		// 銃は両手で胸の前に持っているので、背骨だけで向ける(腕と銃は胸と一緒に回る)
		TwistChain(model, m_SpineNodes, m_GunAimYaw * m_AimWeight, m_GunAimPitch * m_AimWeight);
		// 残ったずれを、もう一度ひねって詰める(背骨は傾いているので、ひねった角度ほどは銃口が回らない。
		// 歩きのアニメーションの揺れもここで消えるので、銃口が照準からずれない)
		float restYaw = 0.0f;
		float restPitch = 0.0f;
		if (gunAim && GunAimCorrection(model, restYaw, restPitch))
		{
			// 2 回合わせても、ひねる角度の合計は上限まで(壁の近くでは狙う点が真横へずれるので)
			const float firstYaw = m_GunAimYaw * m_AimWeight;
			const float firstPitch = m_GunAimPitch * m_AimWeight;
			const float limit = m_Settings.gunAimYawLimitDeg * kDegToRad;
			restYaw = std::clamp(restYaw * m_AimWeight, -limit - firstYaw, limit - firstYaw);
			restPitch = std::clamp(restPitch * m_AimWeight,
				-m_Settings.gunAimDownLimitDeg * kDegToRad - firstPitch, m_Settings.gunAimUpLimitDeg * kDegToRad - firstPitch);
			TwistChain(model, m_SpineNodes, restYaw, restPitch);
		}
	}
	// 撃ったときの反動(ばね)。上半身を少し反らせ、頭はその分を首で打ち消してあまり動かさない。
	// 銃の跳ね上がりは、小物の座標が決まってから(ApplyGunRecoil)
	m_Recoil.Update(deltaTime, m_Settings.recoilFrequency, m_Settings.recoilDamping);
	const float recoil = caught ? 0.0f : m_Recoil.position * m_AimWeight;
	if (std::fabs(recoil) > 0.0005f)
	{
		const float spine = m_Settings.recoilSpineDeg * kDegToRad * recoil;
		TwistChain(model, m_SpineNodes, 0.0f, spine);
		TwistChain(model, m_HeadNodes, 0.0f, -spine * m_Settings.recoilHeadSteady);
	}
	// 右腕の IK の効き具合(銃をしまっている間と、構えている間は 0 = アニメーションの腕のまま)
	const float ikWeight = m_GunWeight * (1.0f - m_AimWeight);

	// ---- 体ごとそちらを向く: ペンライトを向けた角度(いつもの向きとの差)を、上半身と頭にも分ける ----
	//   上半身(背骨): 一部をひねる・反らす。肩ごとそちらを向くので、腕は残りの角度だけ回せばよい
	//   首と頭     : 上半身で向いた残りのほとんどを受け持ち、照らしている所を見る
	// (左右に大きく向けたときは、Game.cpp で足ごと体の向きも変えている)
	// 上下は「まっすぐ前(水平)」から測る。いつもの光の向き(basePitch)はアイスピック持ちで斜め下を向いているので、
	// そこから測ると、前を照らすだけで上を見上げた扱いになり、背中が反って胸を張り、顔も上を向いてしまう
	m_LookYaw += ((aiming ? aimYaw - baseYaw : 0.0f) - m_LookYaw) * blend;
	m_LookPitch += ((aiming ? aimPitch : 0.0f) - m_LookPitch) * blend;
	if (!caught)
	{
		const float spineYaw = m_LookYaw * m_Settings.aimSpineYawShare;
		const float spinePitch = m_LookPitch * m_Settings.aimSpinePitchShare;
		TwistChain(model, m_SpineNodes, spineYaw, spinePitch); // 肩の位置が変わるので、腕の IK より先に
		TwistChain(model, m_HeadNodes,
			(m_LookYaw - spineYaw) * m_Settings.aimHeadShare,
			(m_LookPitch - spinePitch) * m_Settings.aimHeadShare);
	}

	// ---- 右太もものホルスター(背骨を動かし終えてから。腕の IK では腰と脚は動かない)----
	m_HolsterFrame = SocketFrame(model, m_Legs[1].upper, m_ThighReference,
		m_Settings.holsterOffset, m_Settings.holsterAim, m_Settings.holsterUp);
	// 胸のポーチ(しまったペンライト。胸の骨と一緒に動く)
	m_PouchFrame = SocketFrame(model, m_ChestNode, m_ChestReference,
		m_Settings.lightPouchOffset, m_Settings.lightPouchAim, m_Settings.lightPouchUp);
	// 出し入れの途中は、右腕と銃の座標を ApplySwap で決める
	const bool swapped = !caught && ApplySwap(model, player, armSwing);

	const bool grip = m_HasGrip && m_Settings.grip;
	if (grip && !swapped)
	{
		// 右手の握り方 = 銃の握り方
		m_ItemInHand = Matrix::CreateFromQuaternion(m_GunGrip.rotation);
		m_ItemInHand.Translation(m_GunGrip.position);
		// 逆向き(銃から見た手首)の回転だけ。銃の向きから手首の向きを求めるときに使う
		m_HandInItemRotation = m_ItemInHand.Invert();
		m_HandInItemRotation.Translation(Vector3(0.0f, 0.0f, 0.0f));
	}
	const Matrix itemRotation = ItemRotation(m_CurrentArm.aim, m_CurrentArm.up);

	// IK で書き換える前の(アニメーションの)腕と指の形を覚えておく。銃の出し入れ・構えの切り替え中は
	// IK の形とこの形を ikWeight で混ぜる
	const bool useIK = !caught && !swapped && ikWeight > 0.001f;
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
			// 銃を持つ腕には、アニメーションの腕の振りを少し残す
			const float gunSwing = GunSwing();
			const Vector3 target = shoulder->Translation() + ToModel(m_CurrentArm.hand + armSwing * gunSwing);
			const Vector3 pole = ToModel(m_CurrentArm.pole);
			model.ApplyTwoBoneIK(m_Shoulder, m_Elbow, m_Hand, target, pole);
		}
		// 2. 手首の向き = 銃から見た手首の向き × 銃の向き
		//    (お手本で「銃をこう握っていた」手の向きを、今の銃の向きに合わせて回したもの)
		if (grip)
		{
			model.OrientBone(m_Elbow, m_Hand, m_HandInItemRotation * itemRotation, m_Settings.forearmTwistShare);
		}
	}

	// 3. 指をお手本の形にする(銃を持って倒れるときも、握ったまま。構えているときはアニメーションの指のまま)
	if (grip && ((caught && m_GunWeight > 0.5f) || useIK))
	{
		for (std::size_t i = 0; i < m_FingerNodes.size(); ++i)
		{
			model.SetLocalRotation(m_FingerNodes[i], m_FingerRotations[i]);
		}
	}
	// 4. 出し入れ・構えの切り替え中: アニメーションの腕と IK の腕を混ぜる
	if (mixIK)
	{
		for (std::size_t i = 0; i < armNodes.size(); ++i)
		{
			const Quaternion solved = model.GetLocalRotation(armNodes[i]);
			model.SetLocalRotation(armNodes[i], Quaternion::Slerp(animatedRotations[i], solved, ikWeight));
		}
	}
	model.RefreshBones();

	// ---- 銃の座標(右手で握っているとしたときの座標)----
	const Matrix* hand = model.GetNodeGlobal(m_Hand);
	if (hand == nullptr)
	{
		return;
	}
	if (!swapped)
	{
		// 微調整のずれ(銃の右・上・前)。行ベクトルなので、先に掛けると銃の向きで動く
		const Matrix offset = Matrix::CreateTranslation(m_CurrentArm.itemOffset);
		if (grip)
		{
			// 銃は手に固定: 銃 = ずれ × 手首から見た銃 × 手首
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

	// ---- 左手: ペンライトを持つ形 → 撃ったときの跳ね上がり → 銃に添える → ペンライトの出し入れ → リロード ----
	// (銃に添える左手は、ペンライトを持つ形から混ぜて動かすので、ペンライトを持つ形を先に作る。
	//  出し入れは、銃に添えた手・空いた手から始めるので、その後)
	HoldLightInLeftHand(model, caught, leftSwing);
	ApplyGunRecoil(model, recoil);
	SupportGunWithLeftHand(model, caught);
	if (!caught)
	{
		ApplyLightSwap(model, leftSwing);
	}
	ApplyReload(model, caught);

	// ---- 銃の座標: 手に持っている間は手(反動・リロードで動いた後)、しまっている間はホルスター ----
	if (!swapped)
	{
		m_GunFrame = holdingGun ? m_ItemFrame : m_HolsterFrame;
	}
	if (!m_ReloadActive)
	{
		m_MagazineFrame = m_GunFrame; // マガジンは銃に差したまま(ホルスターに入れている間も)
		m_MagazineVisible = true;
	}
	// ---- ペンライト: 左手を動かし終えてから、左手の骨から ----
	UpdateLightFrame(model);
}
