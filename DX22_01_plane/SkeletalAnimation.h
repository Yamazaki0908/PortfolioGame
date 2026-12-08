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

	// 腰の左右の回転を取り除いて、体の向きが変わらないアニメーションにする(その場で向きを変える
	// アニメーション用)。取り除いた回転は SampleRootYaw で読めるので、プレイヤーの向きの方を
	// この回転どおりに回すと、足の踏み替えと体の向きがぴったり合う。LoadFromFile の後に呼ぶ。
	bool ExtractRootYaw(const Skeleton& skeleton);
	bool HasRootYaw() const { return !m_RootYaw.empty(); }
	// 0 秒から time 秒までに回った角度(ラジアン、+ = 右回り。プレイヤーの向きと同じ向き)
	float SampleRootYaw(float time) const;
	float GetRootYawTotal() const { return m_RootYaw.empty() ? 0.0f : m_RootYaw.back().value; }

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
	int m_RootTrack = -1;              // 腰のトラックの番号(m_Tracks の中)
	std::vector<Key<float>> m_RootYaw; // 取り除いた腰の回転(最初のキーからの角度)
};

// a と b を t(0 = a だけ、1 = b だけ)の割合で混ぜる
void BlendPoses(const Pose& a, const Pose& b, float t, Pose& out);

// -----------------------------------------------------------------------------
// 2 本の骨の IK(インバースキネマティクス)
//
// 「手首をこの位置へ」と決めると、肩(upper)とひじ(lower)の回し方を計算で求める。
//   - 上腕と前腕の長さは変えない(届かない所なら、腕をまっすぐ伸ばした所まで)
//   - ひじは pole の方向へ曲げる(例: 下・外側。ひじが変な方を向かないように)
// target と pole はモデル空間。pose のローカルな回転を書き換える。
// 手首が target に届いたら true。
// -----------------------------------------------------------------------------
bool SolveTwoBoneIK(const Skeleton& skeleton, Pose& pose,
	int upper, int lower, int end,
	const DirectX::SimpleMath::Vector3& target,
	const DirectX::SimpleMath::Vector3& pole);

// ノードの向きを「モデル空間でこの向き」と決めて、pose のローカルな回転に書き戻す(位置は変えない)。
// 手首を、持っている物の向きに合わせて回すときに使う。globals は今の pose から計算したもの。
// rotation は回転だけの行列(1 行目 = 右、2 行目 = 上、3 行目 = 前 のような、長さ 1 で直交する 3 本)。
void SetNodeGlobalRotation(const Skeleton& skeleton, Pose& pose,
	const std::vector<DirectX::SimpleMath::Matrix>& globals,
	int node, const DirectX::SimpleMath::Matrix& rotation);

// 手首(end)の向きを rotation にする。ただし、前腕の軸まわりのねじれのうち forearmShare(0 から 1)の
// 割合は前腕(lower)をねじって受け持つ。手首だけを大きくねじると、手首の皮がつぶれて見えるため。
// (人の腕も、手のひらを返すときは前腕の 2 本の骨が回って、手首はほとんどねじれない)
void OrientEndWithForearmTwist(const Skeleton& skeleton, Pose& pose,
	int lower, int end, const DirectX::SimpleMath::Matrix& rotation, float forearmShare);

// Assimp の読み込み設定(モデルとアニメーションで同じにしないと、骨の向きがずれる)
unsigned int GetSkeletalImportFlags();
