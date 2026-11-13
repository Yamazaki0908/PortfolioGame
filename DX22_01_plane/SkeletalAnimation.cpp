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
