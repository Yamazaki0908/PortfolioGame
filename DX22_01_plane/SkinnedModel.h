#pragma once

#include <cstdint>
#include <string>
#include <vector>


#include "GameObject.h"
#include "IndexBuffer.h"
#include "SceneLighting.h"
#include "SkeletalAnimation.h"
#include "VertexBuffer.h"

// スキンメッシュ用の頂点: 普通の頂点に「どの骨に、どれだけ引っぱられるか」(最大 4 本)を足したもの
struct SKINNED_VERTEX
{
	DirectX::SimpleMath::Vector3 position;
	DirectX::SimpleMath::Vector3 normal;
	DirectX::SimpleMath::Color color;
	DirectX::SimpleMath::Vector2 uv;
	uint8_t boneIndex[4];  // 骨の番号
	float boneWeight[4];   // 重み(合計 1)
};

// =============================================================================
// スキンメッシュ(骨で動くモデル)
//
//   1. Init で、モデル(Mixamo の FBX など)の頂点・骨・テクスチャを読み込む
//   2. AddClip でアニメーションのファイルを読み込む(骨の名前で対応させる)
//   3. Play で再生するアニメーションを切り替える(前のアニメーションから fadeSeconds かけて混ぜる)
//   4. 毎フレーム UpdateAnimation で時間を進めて骨の行列を計算し、Draw で描く
//
// 骨の行列は定数バッファ(b3)で頂点シェーダー(shader/skinnedModelVS.hlsl)に送り、
// GPU が頂点ごとに骨の動きを反映する。
// =============================================================================
class SkinnedModel : public GameObject
{
public:
	static constexpr int kMaxBones = 128; // シェーダーの Bones[128] と同じにする

	SkinnedModel(const std::string& path, SceneLighting* lighting);

	void Init() override;
	void Draw(Camera* camera) override;

	bool IsLoaded() const { return !m_Meshes.empty(); }
	void SetVisible(bool visible) { m_Visible = visible; }
	const Skeleton& GetSkeleton() const { return m_Skeleton; }

	// アニメーションを読み込み、その番号を返す(失敗したら -1)。Init の後に呼ぶ。
	int AddClip(const std::string& path, const std::string& rootNodeName = "mixamorig:Hips");
	// その場で向きを変えるアニメーションを読み込む。腰の左右の回転を取り除き、
	// 回った角度は GetClip(番号)->SampleRootYaw で読める(プレイヤーの向きの方を回すため)
	int AddTurnClip(const std::string& path, const std::string& rootNodeName = "mixamorig:Hips");
	const AnimationClip* GetClip(int index) const;

	// clip を再生する。今と同じ clip なら何もしない(restart が true なら最初から)。
	// fadeSeconds: 前のアニメーションから混ぜながら切り替える時間。loop: 繰り返すか
	void Play(int clip, float fadeSeconds, bool loop = true, bool restart = false);
	// 複数のアニメーションを割合で混ぜて再生する(構えたまま前・後ろ・左右へ歩くときなど)。
	// blendId: 混ぜ方の番号。今と同じ blendId なら続きから再生し、割合と速さだけを変える。
	// clips[i] を weights[i] の割合で混ぜ、rates[i] の速さで進める。どのアニメーションも
	// 「1 周の何割か」をそろえて再生するので、長さが違っても足を出すタイミングが合う。
	static constexpr int kMaxBlendClips = 6;
	void PlayBlend(int blendId, const int* clips, const float* weights, const float* rates, int count, float fadeSeconds);
	void SetPlaybackRate(float rate) { m_Rate = rate; }
	int GetCurrentClip() const { return m_Current.clip; }
	// 繰り返さないアニメーションが最後まで再生されたか
	bool IsFinished() const;

	// 時間を進めて、骨の行列を計算する
	void UpdateAnimation(float deltaTime);

	// UpdateAnimation の後に呼ぶ: 腕などを IK で動かし、骨の行列を計算し直す(手首を target へ)
	// target と pole はモデル空間(モデルの単位。Mixamo ならセンチメートル)
	bool ApplyTwoBoneIK(int upper, int lower, int end,
		const DirectX::SimpleMath::Vector3& target, const DirectX::SimpleMath::Vector3& pole);

	// UpdateAnimation の後に呼ぶ: 手首(end)の向きをモデル空間で rotation にする。
	// 前腕(lower)の軸まわりのねじれのうち forearmShare の割合は前腕に受け持たせる。
	// 骨の行列は計算し直さないので、書き換えが終わったら RefreshBones を呼ぶ。
	void OrientBone(int lower, int end, const DirectX::SimpleMath::Matrix& rotation, float forearmShare);
	// ノードのローカルな回転を上書きする(指を握る形にするときなど)。終わったら RefreshBones を呼ぶ。
	void SetLocalRotation(int node, const DirectX::SimpleMath::Quaternion& rotation);
	// ノードの今のローカルな回転(IK で書き換える前の形を覚えておき、後で混ぜるときなど)
	DirectX::SimpleMath::Quaternion GetLocalRotation(int node) const;
	// ノードを、その位置を中心にモデル空間で rotation だけ回す(先の骨も一緒に回る)。
	// 骨の行列もすぐ計算し直すので、続けて別の骨を回してよい
	void RotateNodeInModel(int node, const DirectX::SimpleMath::Quaternion& rotation);
	// ノードをモデル空間で offset だけ動かす(先の骨も一緒に動く)。骨の行列もすぐ計算し直す
	void MoveNodeInModel(int node, const DirectX::SimpleMath::Vector3& offset);
	// ポーズを書き換えた後に、骨の行列(GetNodeGlobal とスキン行列)を計算し直す
	void RefreshBones();

	// 今のポーズでのノードの行列(モデル空間)。手に小物を持たせるときなどに使う
	const DirectX::SimpleMath::Matrix* GetNodeGlobal(int node) const;
	// モデル空間 → ワールドの行列(Transform から作る)
	DirectX::SimpleMath::Matrix GetModelWorldMatrix() const { return m_Transform.GetWorldMatrix(); }

private:
	struct Mesh
	{
		VertexBuffer<SKINNED_VERTEX> vertexBuffer;
		IndexBuffer indexBuffer;
		unsigned int indexCount = 0;
		unsigned int materialIndex = 0;
	};

	// 再生中のアニメーションの状態
	struct Playback
	{
		int clip = -1;
		float time = 0.0f; // 秒(混ぜて再生するときは、1 周の何割か 0〜1)
		bool loop = true;
		// 混ぜて再生するとき(PlayBlend)。blendCount が 0 なら clip を 1 つだけ再生する
		int blendId = -1;
		int blendCount = 0;
		int blendClips[kMaxBlendClips] = {};
		float blendWeights[kMaxBlendClips] = {};
		float blendRates[kMaxBlendClips] = {};
	};

	void Advance(Playback& playback, float deltaTime) const;
	// playback の今の姿勢を out に書く(アニメーションが動かさない骨はバインドポーズ)
	void SamplePlayback(const Playback& playback, Pose& out);
	bool CreateShaders();

	std::string m_FilePath;
	SceneLighting* m_Lighting = nullptr;
	bool m_Visible = true;

	Skeleton m_Skeleton;
	std::vector<AnimationClip> m_Clips;
	std::vector<Mesh> m_Meshes;
	std::vector<std::shared_ptr<Texture>> m_Textures;

	// 再生の状態と、切り替え(フェード)の進み具合
	Playback m_Current;
	Playback m_Previous;
	float m_FadeTime = 0.0f;
	float m_FadeDuration = 0.0f;
	float m_Rate = 1.0f;

	// 計算用(毎フレーム使い回す)
	Pose m_Bind, m_PoseA, m_PoseB, m_PoseC, m_Pose;
	std::vector<DirectX::SimpleMath::Matrix> m_Globals;
	std::vector<DirectX::SimpleMath::Matrix> m_SkinMatrices;

	// GPU
	VertexShader m_VertexShader;          // 骨で動かす頂点シェーダー(頂点の並びも持つ)
	PixelShader m_TexturedPixelShader;
	PixelShader m_UntexturedPixelShader;
};
