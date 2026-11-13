#pragma once

#include <SimpleMath.h>
#include <string>
#include <unordered_map>
#include <vector>

struct aiScene;

// =============================================================================
// 骨(スケルトン)とアニメーションの計算
//
// スキンメッシュのしくみ:
//   モデルの頂点は、いくつかの「骨」に重み付きでくっついている(例: ひじの頂点は
//   上腕 60% + 前腕 40%)。骨が動くと、くっついている頂点も一緒に動く。
//
// ここでは GPU を使わない計算だけを受け持つ(単体テストしやすいように分けている)。
//   - Skeleton      … 骨の親子関係(ノードの木)と、最初の姿勢(バインドポーズ)
//   - AnimationClip … アニメーションファイル 1 つ分。時刻を渡すとその瞬間のポーズを返す
//   - BlendPoses    … 2 つのポーズを混ぜる(歩き → 走り をなめらかにつなぐ)
//
// 行列は DirectX(SimpleMath)と同じ「行ベクトル」の書き方: 頂点 × 行列 の順に掛ける。
// 子の位置 = 子のローカル行列 × 親のワールド行列。
// =============================================================================

// 1 つのノード(骨)のローカルな姿勢: 位置・回転・大きさ
struct BoneTransform
{
	DirectX::SimpleMath::Vector3 position{ 0.0f, 0.0f, 0.0f };
	DirectX::SimpleMath::Quaternion rotation{ 0.0f, 0.0f, 0.0f, 1.0f };
	DirectX::SimpleMath::Vector3 scale{ 1.0f, 1.0f, 1.0f };

	// 大きさ → 回転 → 位置 の順に掛けた行列
	DirectX::SimpleMath::Matrix ToMatrix() const;
};

// ポーズ = 全ノードのローカルな姿勢(Skeleton のノードと同じ番号で並ぶ)
using Pose = std::vector<BoneTransform>;

class Skeleton
{
public:
	struct Node
	{
		std::string name;
		int parent = -1;     // 親ノードの番号(-1 = 一番上)。親は必ず子より前に並ぶ
		BoneTransform bind;  // 最初の姿勢(アニメーションがないときの形)
	};

	struct Bone
	{
		int node = -1; // この骨がどのノードか
		// オフセット行列: モデルの頂点を「この骨から見た位置」に直す行列。
		// これに骨の今のワールド行列を掛けると、骨と一緒に動いた頂点の位置になる。
		DirectX::SimpleMath::Matrix offset;
	};

	// Assimp のシーンからノードの木を作る(骨はメッシュを読みながら AddBone で足す)
	void BuildFromScene(const aiScene* scene);
	// 骨を足して番号を返す(同じ名前の骨はまとめる。ノードが見つからなければ -1)
	int AddBone(const std::string& name, const DirectX::SimpleMath::Matrix& offset);

	int FindNode(const std::string& name) const;
	const std::vector<Node>& GetNodes() const { return m_Nodes; }
	const std::vector<Bone>& GetBones() const { return m_Bones; }

	void GetBindPose(Pose& out) const;
	// ローカルなポーズ → 各ノードのモデル空間の行列(親から順に掛けていく)
	void ComputeGlobals(const Pose& pose, std::vector<DirectX::SimpleMath::Matrix>& globals) const;
	// 各骨のスキン行列(オフセット × ワールド)。頂点シェーダーにこれを送る
	void ComputeSkinMatrices(const std::vector<DirectX::SimpleMath::Matrix>& globals,
		std::vector<DirectX::SimpleMath::Matrix>& out) const;

private:
	std::vector<Node> m_Nodes;
	std::vector<Bone> m_Bones;
	std::unordered_map<std::string, int> m_NodeIndex;
	std::unordered_map<std::string, int> m_BoneIndex;
};

class AnimationClip
{
public:
	// アニメーションファイル(Mixamo の Without Skin の FBX など)を読む。
	// rootNodeName の骨(Mixamo なら腰 "mixamorig:Hips")の水平の移動は取り除いて、
	// その場で動くアニメーションにする(In Place)。取り除いた移動の速さと向きは覚えておく。
	bool LoadFromFile(const std::string& path, const Skeleton& skeleton,
		const std::string& rootNodeName, std::string* log);

	// time 秒の瞬間のポーズを pose に書き込む(このクリップが動かすノードだけ上書きする)
	void Sample(float time, Pose& pose) const;

	const std::string& GetName() const { return m_Name; }
	float GetDuration() const { return m_Duration; }
	// 取り除いた移動の速さ(モデルの単位 / 秒)。0 ならその場の動き
	float GetRootMotionSpeed() const { return m_RootMotionSpeed; }
	// 取り除いた移動の向き(モデル空間、水平、長さ 1)。前へ歩くアニメなら、これがモデルの正面
	const DirectX::SimpleMath::Vector3& GetRootMotionDirection() const { return m_RootMotionDirection; }

private:
	template <typename T>
	struct Key
	{
		float time; // 秒
		T value;
	};

	struct Track
	{
		int node = -1;
		std::vector<Key<DirectX::SimpleMath::Vector3>> positions;
		std::vector<Key<DirectX::SimpleMath::Quaternion>> rotations;
		std::vector<Key<DirectX::SimpleMath::Vector3>> scales;
	};

	std::string m_Name;
	std::vector<Track> m_Tracks;
	float m_Duration = 0.0f;
	float m_RootMotionSpeed = 0.0f;
	DirectX::SimpleMath::Vector3 m_RootMotionDirection{ 0.0f, 0.0f, 1.0f };
};

// a と b を t(0 = a だけ、1 = b だけ)の割合で混ぜる
void BlendPoses(const Pose& a, const Pose& b, float t, Pose& out);

// Assimp の読み込み設定(モデルとアニメーションで同じにしないと、骨の向きがずれる)
unsigned int GetSkeletalImportFlags();
