#include "SkeletalAnimation.h"

#include <algorithm>
#include <cmath>
#include <functional>
#include <sstream>

#include <assimp/Importer.hpp>
#include <assimp/postprocess.h>
#include <assimp/scene.h>

using DirectX::SimpleMath::Matrix;
using DirectX::SimpleMath::Quaternion;
using DirectX::SimpleMath::Vector3;

namespace
{
	// Assimp の行列(列ベクトル用)を DirectX の行列(行ベクトル用)に直す = 転置する
	Matrix ToMatrix(const aiMatrix4x4& m)
	{
		return Matrix(
			m.a1, m.b1, m.c1, m.d1,
			m.a2, m.b2, m.c2, m.d2,
			m.a3, m.b3, m.c3, m.d3,
			m.a4, m.b4, m.c4, m.d4);
	}

	// 行列を位置・回転・大きさに分ける
	BoneTransform Decompose(const Matrix& matrix)
	{
		DirectX::XMVECTOR scale, rotation, translation;
		DirectX::XMMatrixDecompose(&scale, &rotation, &translation, matrix);
		BoneTransform result;
		DirectX::XMStoreFloat3(&result.scale, scale);
		DirectX::XMStoreFloat4(&result.rotation, rotation);
		DirectX::XMStoreFloat3(&result.position, translation);
		return result;
	}

	// keys の中で time をはさむ 2 つのキーを探し、間の割合 t を返す
	template <typename KeyT>
	void FindKeys(const std::vector<KeyT>& keys, float time, std::size_t& a, std::size_t& b, float& t)
	{
		if (keys.size() == 1 || time <= keys.front().time)
		{
			a = b = 0; t = 0.0f; return;
		}
		if (time >= keys.back().time)
		{
			a = b = keys.size() - 1; t = 0.0f; return;
		}
		// time より後ろにある最初のキー(二分探索)
		const auto next = std::upper_bound(keys.begin(), keys.end(), time,
			[](float value, const KeyT& key) { return value < key.time; });
		b = static_cast<std::size_t>(next - keys.begin());
		a = b - 1;
		const float span = keys[b].time - keys[a].time;
		t = span > 0.0f ? (time - keys[a].time) / span : 0.0f;
	}

	// 角度を -π〜π にそろえる
	float WrapAngle(float angle)
	{
		constexpr float kPi = 3.14159265359f;
		while (angle > kPi) { angle -= 2.0f * kPi; }
		while (angle < -kPi) { angle += 2.0f * kPi; }
		return angle;
	}
}

unsigned int GetSkeletalImportFlags()
{
	// 左手座標系(DirectX)に直す。モデルとアニメーションの両方で同じ設定にする。
	return aiProcess_ConvertToLeftHanded;
}

Matrix BoneTransform::ToMatrix() const
{
	return Matrix::CreateScale(scale) * Matrix::CreateFromQuaternion(rotation) * Matrix::CreateTranslation(position);
}

// =============================================================================
// Skeleton
// =============================================================================

void Skeleton::BuildFromScene(const aiScene* scene)
{
	m_Nodes.clear();
	m_Bones.clear();
	m_NodeIndex.clear();
	m_BoneIndex.clear();
	if (scene == nullptr || scene->mRootNode == nullptr)
	{
		return;
	}

	// 親から先にたどって並べる(親の番号 < 子の番号 になるので、前から順に計算できる)
	std::function<void(const aiNode*, int)> visit = [&](const aiNode* node, int parent)
	{
		Node entry;
		entry.name = node->mName.C_Str();
		entry.parent = parent;
		entry.bind = Decompose(ToMatrix(node->mTransformation));
		const int index = static_cast<int>(m_Nodes.size());
		m_Nodes.push_back(entry);
		m_NodeIndex[entry.name] = index;
		for (unsigned int i = 0; i < node->mNumChildren; ++i)
		{
			visit(node->mChildren[i], index);
		}
	};
	visit(scene->mRootNode, -1);
}

int Skeleton::AddBone(const std::string& name, const Matrix& offset)
{
	const auto found = m_BoneIndex.find(name);
	if (found != m_BoneIndex.end())
	{
		return found->second; // 2 つのメッシュが同じ骨を使っているときはまとめる
	}
	const int node = FindNode(name);
	if (node < 0)
	{
		return -1;
	}
	Bone bone;
	bone.node = node;
	bone.offset = offset;
	const int index = static_cast<int>(m_Bones.size());
	m_Bones.push_back(bone);
	m_BoneIndex[name] = index;
	return index;
}

int Skeleton::FindNode(const std::string& name) const
{
	const auto found = m_NodeIndex.find(name);
	return found != m_NodeIndex.end() ? found->second : -1;
}

void Skeleton::GetBindPose(Pose& out) const
{
	out.resize(m_Nodes.size());
	for (std::size_t i = 0; i < m_Nodes.size(); ++i)
	{
		out[i] = m_Nodes[i].bind;
	}
}

void Skeleton::ComputeGlobals(const Pose& pose, std::vector<Matrix>& globals) const
{
	globals.resize(m_Nodes.size());
	for (std::size_t i = 0; i < m_Nodes.size(); ++i)
	{
		const Matrix local = (i < pose.size() ? pose[i] : m_Nodes[i].bind).ToMatrix();
		const int parent = m_Nodes[i].parent;
		// 子のワールド = 子のローカル × 親のワールド(親は先に計算済み)
		globals[i] = parent >= 0 ? local * globals[parent] : local;
	}
}

void Skeleton::ComputeSkinMatrices(const std::vector<Matrix>& globals, std::vector<Matrix>& out) const
{
	out.resize(m_Bones.size());
	for (std::size_t i = 0; i < m_Bones.size(); ++i)
	{
		// 頂点 × オフセット(骨から見た位置へ)× 骨の今のワールド行列 = 骨と一緒に動いた頂点
		out[i] = m_Bones[i].offset * globals[m_Bones[i].node];
	}
}

// =============================================================================
// AnimationClip
// =============================================================================

bool AnimationClip::LoadFromFile(const std::string& path, const Skeleton& skeleton,
	const std::string& rootNodeName, std::string* log)
{
	std::ostringstream out;
	m_Tracks.clear();
	m_Name = path;
	m_Duration = 0.0f;
	m_RootMotionSpeed = 0.0f;
	m_RootTrack = -1;
	m_RootYaw.clear();

	Assimp::Importer importer;
	// FBX のピボット用の補助ノードを作らせない(アニメーションのノード名と骨の名前をそろえるため)
	importer.SetPropertyBool(AI_CONFIG_IMPORT_FBX_PRESERVE_PIVOTS, false);
	const aiScene* scene = importer.ReadFile(path, GetSkeletalImportFlags());
	if (scene == nullptr || scene->mNumAnimations == 0)
	{
		out << "Animation load failed: " << path << " " << importer.GetErrorString() << "\n";
		if (log != nullptr) { *log += out.str(); }
		return false;
	}

	const aiAnimation* animation = scene->mAnimations[0];
	const double ticksPerSecond = animation->mTicksPerSecond > 0.0 ? animation->mTicksPerSecond : 25.0;
	m_Duration = static_cast<float>(animation->mDuration / ticksPerSecond);

	int unmatched = 0;
	int rootTrack = -1;
	for (unsigned int c = 0; c < animation->mNumChannels; ++c)
	{
		const aiNodeAnim* channel = animation->mChannels[c];
		const int node = skeleton.FindNode(channel->mNodeName.C_Str());
		if (node < 0)
		{
			++unmatched; // このモデルにない骨(指の先など)は無視する
			continue;
		}

		Track track;
		track.node = node;
		for (unsigned int k = 0; k < channel->mNumPositionKeys; ++k)
		{
			const aiVectorKey& key = channel->mPositionKeys[k];
			track.positions.push_back({ static_cast<float>(key.mTime / ticksPerSecond),
				Vector3(key.mValue.x, key.mValue.y, key.mValue.z) });
		}
		for (unsigned int k = 0; k < channel->mNumRotationKeys; ++k)
		{
			const aiQuatKey& key = channel->mRotationKeys[k];
			// Assimp は (w, x, y, z)、SimpleMath は (x, y, z, w) の順
			track.rotations.push_back({ static_cast<float>(key.mTime / ticksPerSecond),
				Quaternion(key.mValue.x, key.mValue.y, key.mValue.z, key.mValue.w) });
		}
		for (unsigned int k = 0; k < channel->mNumScalingKeys; ++k)
		{
			const aiVectorKey& key = channel->mScalingKeys[k];
			track.scales.push_back({ static_cast<float>(key.mTime / ticksPerSecond),
				Vector3(key.mValue.x, key.mValue.y, key.mValue.z) });
		}
		if (rootNodeName == channel->mNodeName.C_Str())
		{
			rootTrack = static_cast<int>(m_Tracks.size());
		}
		m_Tracks.push_back(track);
	}
	m_RootTrack = rootTrack;

	// ---- 腰の水平の移動を取り除く(In Place にする) ----
	if (rootTrack >= 0 && m_Tracks[rootTrack].positions.size() >= 2 && m_Duration > 0.0f)
	{
		Track& root = m_Tracks[rootTrack];
		const Vector3 first = root.positions.front().value;
		const Vector3 last = root.positions.back().value;

		// 移動した量を、腰の親の向きを使ってモデル空間に直す(親が回転していても正しい向きになる)
		Pose bind;
		skeleton.GetBindPose(bind);
		std::vector<Matrix> globals;
		skeleton.ComputeGlobals(bind, globals);
		const int parent = skeleton.GetNodes()[root.node].parent;
		Vector3 travel(last.x - first.x, 0.0f, last.z - first.z);
		if (parent >= 0)
		{
			travel = Vector3::TransformNormal(travel, globals[parent]);
			travel.y = 0.0f;
		}
		const float distance = travel.Length();
		m_RootMotionSpeed = distance / m_Duration;
		if (distance > 0.001f)
		{
			m_RootMotionDirection = travel / distance;
		}

		// 上下の揺れ(y)は残し、水平(x と z)は最初の位置に固定する
		for (auto& key : root.positions)
		{
			key.value.x = first.x;
			key.value.z = first.z;
		}
	}

	out << "Animation loaded: " << path << " (" << m_Duration << " s, "
		<< m_Tracks.size() << " tracks, " << unmatched << " unmatched, root speed "
		<< m_RootMotionSpeed << ")\n";
	if (log != nullptr) { *log += out.str(); }
	return !m_Tracks.empty();
}

bool AnimationClip::ExtractRootYaw(const Skeleton& skeleton)
{
	m_RootYaw.clear();
	if (m_RootTrack < 0 || m_Tracks[m_RootTrack].rotations.size() < 2)
	{
		return false;
	}
	Track& root = m_Tracks[m_RootTrack];

	// 腰の親の向き(モデル空間、回転だけ)。腰の回転 × 親の回転 = 腰のモデル空間での回転
	Pose bind;
	skeleton.GetBindPose(bind);
	std::vector<Matrix> globals;
	skeleton.ComputeGlobals(bind, globals);
	const int parent = skeleton.GetNodes()[root.node].parent;
	Matrix parentRotation;
	if (parent >= 0)
	{
		parentRotation = Matrix::CreateFromQuaternion(Decompose(globals[parent]).rotation);
	}
	const Matrix parentInverse = parentRotation.Transpose(); // 回転だけの行列の逆 = 転置
	auto modelRotation = [&parentRotation](const Quaternion& local)
	{
		return Matrix::CreateFromQuaternion(local) * parentRotation;
	};

	// 最初のキーでモデルの正面(+Z)を向いている、腰から見た向き。
	// これが各キーでどちらを向いているかで、腰が左右に何度回ったかを測る
	const Matrix first = modelRotation(root.rotations.front().value);
	const Vector3 probe = Vector3::TransformNormal(Vector3(0.0f, 0.0f, 1.0f), first.Transpose());

	float previousYaw = 0.0f;
	float turned = 0.0f; // 一周を超えても続けて数える(-π〜π で折り返さない)
	Quaternion previous;
	for (std::size_t i = 0; i < root.rotations.size(); ++i)
	{
		auto& key = root.rotations[i];
		const Matrix rotation = modelRotation(key.value);
		const Vector3 heading = Vector3::TransformNormal(probe, rotation);
		const float yaw = std::atan2(heading.x, heading.z);
		if (i > 0)
		{
			turned += WrapAngle(yaw - previousYaw);
		}
		previousYaw = yaw;
		m_RootYaw.push_back({ key.time, turned });

		// 回った分を逆に回して、腰がいつも最初の向きを向くようにする
		// (CreateRotationY(a) は +Z を +X の方へ a 回す = atan2(x, z) が a 増える)
		Quaternion fixed = Quaternion::CreateFromRotationMatrix(rotation * Matrix::CreateRotationY(-turned) * parentInverse);
		fixed.Normalize();
		if (i > 0 && fixed.Dot(previous) < 0.0f)
		{
			fixed = -fixed; // 隣のキーと同じ側にそろえる(Slerp が遠回りしないように)
		}
		key.value = fixed;
		previous = fixed;
	}
	return true;
}

float AnimationClip::SampleRootYaw(float time) const
{
	if (m_RootYaw.empty())
	{
		return 0.0f;
	}
	std::size_t a, b;
	float t;
	FindKeys(m_RootYaw, std::clamp(time, 0.0f, m_Duration), a, b, t);
	return m_RootYaw[a].value + (m_RootYaw[b].value - m_RootYaw[a].value) * t;
}

void AnimationClip::Sample(float time, Pose& pose) const
{
	time = std::clamp(time, 0.0f, m_Duration);
	for (const Track& track : m_Tracks)
	{
		if (track.node < 0 || track.node >= static_cast<int>(pose.size()))
		{
			continue;
		}
		BoneTransform& target = pose[track.node];
		std::size_t a, b;
		float t;
		if (!track.positions.empty())
		{
			FindKeys(track.positions, time, a, b, t);
			target.position = Vector3::Lerp(track.positions[a].value, track.positions[b].value, t);
		}
		if (!track.rotations.empty())
		{
			FindKeys(track.rotations, time, a, b, t);
			target.rotation = Quaternion::Slerp(track.rotations[a].value, track.rotations[b].value, t);
		}
		if (!track.scales.empty())
		{
			FindKeys(track.scales, time, a, b, t);
			target.scale = Vector3::Lerp(track.scales[a].value, track.scales[b].value, t);
		}
	}
}

// =============================================================================
// 2 本の骨の IK
// =============================================================================

namespace
{
	// ベクトル from を to の向きへ回す回転行列(行ベクトル用)。
	// 回転の向き(右回り・左回り)を間違えないように、両方を試して合う方を使う。
	Matrix RotationBetween(Vector3 from, Vector3 to)
	{
		from.Normalize();
		to.Normalize();
		Vector3 axis = from.Cross(to);
		const float axisLength = axis.Length();
		const float cosAngle = std::clamp(from.Dot(to), -1.0f, 1.0f);
		if (axisLength < 0.00001f)
		{
			return Matrix(); // ほぼ同じ向き(真逆はこの IK では起きないので扱わない)
		}
		axis /= axisLength;
		const float angle = std::acos(cosAngle);
		const Matrix a = Matrix::CreateFromAxisAngle(axis, angle);
		const Matrix b = Matrix::CreateFromAxisAngle(axis, -angle);
		const float errorA = (Vector3::TransformNormal(from, a) - to).LengthSquared();
		const float errorB = (Vector3::TransformNormal(from, b) - to).LengthSquared();
		return errorA <= errorB ? a : b;
	}

	// ノードを、モデル空間の点 pivot を中心に rotation だけ回し、ローカルな姿勢に書き戻す
	void RotateNodeAround(const Skeleton& skeleton, Pose& pose, const std::vector<Matrix>& globals,
		int node, const Matrix& rotation, const Vector3& pivot)
	{
		// 新しいワールド = 今のワールド × (pivot を原点へ → 回す → 戻す)
		const Matrix newGlobal = globals[node] *
			Matrix::CreateTranslation(-pivot) * rotation * Matrix::CreateTranslation(pivot);
		// ローカル = ワールド × 親のワールドの逆行列
		const int parent = skeleton.GetNodes()[node].parent;
		const Matrix local = parent >= 0 ? newGlobal * globals[parent].Invert() : newGlobal;
		pose[node] = Decompose(local);
	}
}

bool SolveTwoBoneIK(const Skeleton& skeleton, Pose& pose,
	int upper, int lower, int end, const Vector3& target, const Vector3& pole)
{
	const int count = static_cast<int>(skeleton.GetNodes().size());
	if (upper < 0 || lower < 0 || end < 0 || upper >= count || lower >= count || end >= count)
	{
		return false;
	}

	std::vector<Matrix> globals;
	skeleton.ComputeGlobals(pose, globals);
	const Vector3 shoulder = globals[upper].Translation();
	const Vector3 elbow = globals[lower].Translation();
	const Vector3 wrist = globals[end].Translation();
	const float upperLength = (elbow - shoulder).Length();
	const float lowerLength = (wrist - elbow).Length();

	// 肩から目標までの距離。腕の長さより遠ければ、まっすぐ伸ばした所まで
	Vector3 toTarget = target - shoulder;
	float distance = toTarget.Length();
	if (distance < 0.0001f)
	{
		return false;
	}
	const Vector3 direction = toTarget / distance;
	const bool reachable = distance <= upperLength + lowerLength - 0.001f;
	distance = std::clamp(distance,
		std::fabs(upperLength - lowerLength) + 0.001f, upperLength + lowerLength - 0.001f);

	// ひじを曲げる向き: pole のうち、肩 → 目標の向きに直角な成分
	Vector3 bend = pole - direction * pole.Dot(direction);
	if (bend.LengthSquared() < 0.000001f)
	{
		bend = (elbow - shoulder) - direction * (elbow - shoulder).Dot(direction); // 今の曲げ方を使う
	}
	bend.Normalize();

	// 余弦定理で肩の角度を求め、新しいひじの位置を決める
	const float cosShoulder = std::clamp(
		(upperLength * upperLength + distance * distance - lowerLength * lowerLength) /
		(2.0f * upperLength * distance), -1.0f, 1.0f);
	const float sinShoulder = std::sqrt(1.0f - cosShoulder * cosShoulder);
	const Vector3 newElbow = shoulder + direction * (upperLength * cosShoulder) + bend * (upperLength * sinShoulder);
	const Vector3 newWrist = shoulder + direction * distance;

	// 1. 上腕を回して、ひじを新しい位置へ
	RotateNodeAround(skeleton, pose, globals, upper, RotationBetween(elbow - shoulder, newElbow - shoulder), shoulder);
	// 2. 前腕を回して、手首を新しい位置へ(上腕を回したので、計算し直してから)
	skeleton.ComputeGlobals(pose, globals);
	const Vector3 movedElbow = globals[lower].Translation();
	const Vector3 movedWrist = globals[end].Translation();
	RotateNodeAround(skeleton, pose, globals, lower, RotationBetween(movedWrist - movedElbow, newWrist - movedElbow), movedElbow);
	return reachable;
}

void SetNodeGlobalRotation(const Skeleton& skeleton, Pose& pose, const std::vector<Matrix>& globals,
	int node, const Matrix& rotation)
{
	const int count = static_cast<int>(skeleton.GetNodes().size());
	if (node < 0 || node >= count || static_cast<int>(globals.size()) != count)
	{
		return;
	}
	// 新しいワールド = 決めた向き + 今の位置
	Matrix newGlobal = rotation;
	newGlobal.Translation(globals[node].Translation());
	// ローカル = ワールド × 親のワールドの逆行列。回転だけを取り出して書き戻す
	// (位置と大きさはアニメーションのまま。骨の長さが変わらないように)
	const int parent = skeleton.GetNodes()[node].parent;
	const Matrix local = parent >= 0 ? newGlobal * globals[parent].Invert() : newGlobal;
	Vector3 scale, translation;
	Quaternion localRotation;
	Matrix(local).Decompose(scale, localRotation, translation);
	localRotation.Normalize();
	pose[node].rotation = localRotation;
}

void OrientEndWithForearmTwist(const Skeleton& skeleton, Pose& pose,
	int lower, int end, const Matrix& rotation, float forearmShare)
{
	const int count = static_cast<int>(skeleton.GetNodes().size());
	if (lower < 0 || end < 0 || lower >= count || end >= count)
	{
		return;
	}
	std::vector<Matrix> globals;
	skeleton.ComputeGlobals(pose, globals);

	// ---- 1. 前腕の軸まわりに、手首をどれだけねじる必要があるかを求める ----
	// 前腕の軸 = ひじ → 手首。手首の軸のうち、前腕の軸と一番直角に近いものを、
	// 前腕の軸に直角な面へ映して、「今」と「なりたい向き」の間の角度を測る。
	const Vector3 elbow = globals[lower].Translation();
	Vector3 axis = globals[end].Translation() - elbow;
	if (forearmShare > 0.0f && axis.LengthSquared() > 0.0001f)
	{
		axis.Normalize();
		const Matrix& current = globals[end];
		const Vector3 currentRows[3] = {
			Vector3(current._11, current._12, current._13),
			Vector3(current._21, current._22, current._23),
			Vector3(current._31, current._32, current._33) };
		const Vector3 wantedRows[3] = {
			Vector3(rotation._11, rotation._12, rotation._13),
			Vector3(rotation._21, rotation._22, rotation._23),
			Vector3(rotation._31, rotation._32, rotation._33) };
		int row = 0;
		for (int i = 1; i < 3; ++i)
		{
			if (std::fabs(currentRows[i].Dot(axis)) < std::fabs(currentRows[row].Dot(axis))) { row = i; }
		}
		Vector3 from = currentRows[row] - axis * currentRows[row].Dot(axis);
		Vector3 to = wantedRows[row] - axis * wantedRows[row].Dot(axis);
		if (from.LengthSquared() > 0.0001f && to.LengthSquared() > 0.0001f)
		{
			from.Normalize();
			to.Normalize();
			// 回す向き(+/-)は、両方試して近くなる方を選ぶ(RotationBetween と同じ考え方)
			const float angle = std::acos(std::clamp(from.Dot(to), -1.0f, 1.0f));
			const Matrix plus = Matrix::CreateFromAxisAngle(axis, angle);
			const Matrix minus = Matrix::CreateFromAxisAngle(axis, -angle);
			const float sign = (Vector3::TransformNormal(from, plus) - to).LengthSquared() <=
				(Vector3::TransformNormal(from, minus) - to).LengthSquared() ? 1.0f : -1.0f;

			// ---- 2. そのうち forearmShare の分だけ、前腕をひじを中心にねじる(手首の位置は軸の上なので動かない)----
			const Matrix twist = Matrix::CreateFromAxisAngle(axis, sign * angle * std::clamp(forearmShare, 0.0f, 1.0f));
			RotateNodeAround(skeleton, pose, globals, lower, twist, elbow);
			skeleton.ComputeGlobals(pose, globals);
		}
	}

	// ---- 3. 残りは手首で合わせる ----
	SetNodeGlobalRotation(skeleton, pose, globals, end, rotation);
}

void BlendPoses(const Pose& a, const Pose& b, float t, Pose& out)
{
	const std::size_t count = (std::min)(a.size(), b.size());
	out.resize(count);
	for (std::size_t i = 0; i < count; ++i)
	{
		out[i].position = Vector3::Lerp(a[i].position, b[i].position, t);
		out[i].rotation = Quaternion::Slerp(a[i].rotation, b[i].rotation, t);
		out[i].scale = Vector3::Lerp(a[i].scale, b[i].scale, t);
	}
}
