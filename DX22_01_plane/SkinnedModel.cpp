#include "SkinnedModel.h"

#include <Windows.h>

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <iostream>
#include <sstream>
#include <utility>

#include <assimp/Importer.hpp>
#include <assimp/postprocess.h>
#include <assimp/scene.h>

#include "Camera.h"
#include "ModelTexture.h"
#include "Renderer.h"

using DirectX::SimpleMath::Color;
using DirectX::SimpleMath::Matrix;
using DirectX::SimpleMath::Quaternion;
using DirectX::SimpleMath::Vector2;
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

	// 頂点に骨の重みを足す。4 本までで、それより多いときは一番軽いものと入れ替える
	void AddWeight(SKINNED_VERTEX& vertex, int bone, float weight)
	{
		int lightest = 0;
		for (int i = 0; i < 4; ++i)
		{
			if (vertex.boneWeight[i] == 0.0f)
			{
				vertex.boneIndex[i] = static_cast<uint8_t>(bone);
				vertex.boneWeight[i] = weight;
				return;
			}
			if (vertex.boneWeight[i] < vertex.boneWeight[lightest])
			{
				lightest = i;
			}
		}
		if (weight > vertex.boneWeight[lightest])
		{
			vertex.boneIndex[lightest] = static_cast<uint8_t>(bone);
			vertex.boneWeight[lightest] = weight;
		}
	}
}

SkinnedModel::SkinnedModel(const std::string& path, SceneLighting* lighting)
	: m_FilePath(path), m_Lighting(lighting)
{
	// 読み込みは Init で行う(GPU の準備ができてから)
}

// =============================================================================
// 読み込み
// =============================================================================

void SkinnedModel::Init()
{
	if (IsLoaded())
	{
		return;
	}

	std::ostringstream output;
	Assimp::Importer importer;
	// アニメーションのノード名と骨の名前をそろえるため、FBX のピボット用の補助ノードを作らせない
	importer.SetPropertyBool(AI_CONFIG_IMPORT_FBX_PRESERVE_PIVOTS, false);
	const unsigned int flags = GetSkeletalImportFlags() |
		aiProcess_Triangulate |       // 三角形にそろえる
		aiProcess_GenSmoothNormals |  // 法線がなければ作る
		aiProcess_LimitBoneWeights;   // 1 頂点あたりの骨を 4 本までにする(シェーダーが 4 本まで)
	// ※ PreTransformVertices は使わない(骨の親子関係が消えてしまうため)

	const aiScene* scene = importer.ReadFile(m_FilePath, flags);
	if (scene == nullptr || scene->mRootNode == nullptr ||
		(scene->mFlags & AI_SCENE_FLAGS_INCOMPLETE) != 0)
	{
		output << "Skinned model load failed: " << m_FilePath << " " << importer.GetErrorString() << "\n";
		OutputDebugStringA(output.str().c_str());
		std::cout << output.str() << std::flush;
		return;
	}

	// ---- 骨の親子関係(ノードの木)----
	m_Skeleton.BuildFromScene(scene);

	// ---- テクスチャ ----
	const std::filesystem::path modelDirectory = std::filesystem::path(m_FilePath).parent_path();
	m_Textures.clear();
	m_Textures.resize(scene->mNumMaterials);
	for (unsigned int i = 0; i < scene->mNumMaterials; ++i)
	{
		output << "Material[" << i << "]:\n";
		LoadModelTexture(scene, scene->mMaterials[i], modelDirectory, m_Textures[i], output);
	}

	// ---- メッシュ: 頂点・骨の重み・インデックス ----
	for (unsigned int m = 0; m < scene->mNumMeshes; ++m)
	{
		const aiMesh* mesh = scene->mMeshes[m];
		std::vector<SKINNED_VERTEX> vertices(mesh->mNumVertices);
		for (unsigned int v = 0; v < mesh->mNumVertices; ++v)
		{
			SKINNED_VERTEX& vertex = vertices[v];
			vertex.position = Vector3(mesh->mVertices[v].x, mesh->mVertices[v].y, mesh->mVertices[v].z);
			vertex.normal = mesh->HasNormals()
				? Vector3(mesh->mNormals[v].x, mesh->mNormals[v].y, mesh->mNormals[v].z)
				: Vector3(0.0f, 1.0f, 0.0f);
			vertex.color = Color(1.0f, 1.0f, 1.0f, 1.0f); // テクスチャの色のまま
			vertex.uv = mesh->HasTextureCoords(0)
				? Vector2(mesh->mTextureCoords[0][v].x, mesh->mTextureCoords[0][v].y)
				: Vector2(0.0f, 0.0f);
			for (int i = 0; i < 4; ++i)
			{
				vertex.boneIndex[i] = 0;
				vertex.boneWeight[i] = 0.0f;
			}
		}

		// 骨ごとに「どの頂点を、どれだけ引っぱるか」が入っているので、頂点の側に書き写す
		for (unsigned int b = 0; b < mesh->mNumBones; ++b)
		{
			const aiBone* bone = mesh->mBones[b];
			const int boneIndex = m_Skeleton.AddBone(bone->mName.C_Str(), ToMatrix(bone->mOffsetMatrix));
			if (boneIndex < 0 || boneIndex >= kMaxBones)
			{
				output << "  bone skipped: " << bone->mName.C_Str() << "\n";
				continue;
			}
			for (unsigned int w = 0; w < bone->mNumWeights; ++w)
			{
				const aiVertexWeight& weight = bone->mWeights[w];
				AddWeight(vertices[weight.mVertexId], boneIndex, weight.mWeight);
			}
		}

		// 重みの合計を 1 にそろえる(4 本に減らしたときに合計がずれるため)
		for (SKINNED_VERTEX& vertex : vertices)
		{
			const float total = vertex.boneWeight[0] + vertex.boneWeight[1] + vertex.boneWeight[2] + vertex.boneWeight[3];
			if (total > 0.0f)
			{
				for (int i = 0; i < 4; ++i) { vertex.boneWeight[i] /= total; }
			}
			else
			{
				vertex.boneWeight[0] = 1.0f; // どの骨にも付いていない頂点(普通はない)
			}
		}

		std::vector<unsigned int> indices;
		indices.reserve(mesh->mNumFaces * 3);
		for (unsigned int f = 0; f < mesh->mNumFaces; ++f)
		{
			const aiFace& face = mesh->mFaces[f];
			if (face.mNumIndices == 3)
			{
				indices.insert(indices.end(), { face.mIndices[0], face.mIndices[1], face.mIndices[2] });
			}
		}
		if (vertices.empty() || indices.empty())
		{
			continue;
		}

		Mesh gpuMesh;
		gpuMesh.vertexBuffer.Create(vertices);
		gpuMesh.indexBuffer.Create(indices);
		gpuMesh.indexCount = static_cast<unsigned int>(indices.size());
		gpuMesh.materialIndex = mesh->mMaterialIndex;
		m_Meshes.push_back(std::move(gpuMesh));
		output << "Skinned mesh[" << m << "] vertices=" << vertices.size() << " bones=" << mesh->mNumBones << "\n";
	}

	output << "Skeleton: " << m_Skeleton.GetNodes().size() << " nodes, " << m_Skeleton.GetBones().size() << " bones\n";
	if (!CreateShaders())
	{
		output << "Skinned model shader creation failed\n";
		m_Meshes.clear();
	}

	// 最初はバインドポーズ(アニメーションなし)
	m_Skeleton.GetBindPose(m_Bind);
	m_Pose = m_Bind;
	m_Skeleton.ComputeGlobals(m_Pose, m_Globals);
	m_Skeleton.ComputeSkinMatrices(m_Globals, m_SkinMatrices);

	OutputDebugStringA(output.str().c_str());
	std::cout << output.str() << std::flush;
	// importer が消えるときに、読み込んだデータ(埋め込みテクスチャを含めて 100MB 以上)も捨てられる
}

bool SkinnedModel::CreateShaders()
{
	// 頂点の並び(SKINNED_VERTEX と同じ順番・同じ型にする)
	static const D3D12_INPUT_ELEMENT_DESC layout[] =
	{
		{ "POSITION", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, D3D12_APPEND_ALIGNED_ELEMENT, D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0 },
		{ "NORMAL", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, D3D12_APPEND_ALIGNED_ELEMENT, D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0 },
		{ "COLOR", 0, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, D3D12_APPEND_ALIGNED_ELEMENT, D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0 },
		{ "TEXCOORD", 0, DXGI_FORMAT_R32G32_FLOAT, 0, D3D12_APPEND_ALIGNED_ELEMENT, D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0 },
		{ "BLENDINDICES", 0, DXGI_FORMAT_R8G8B8A8_UINT, 0, D3D12_APPEND_ALIGNED_ELEMENT, D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0 },
		{ "BLENDWEIGHT", 0, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, D3D12_APPEND_ALIGNED_ELEMENT, D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0 },
	};
	if (FAILED(Renderer::CreateVertexShader(m_VertexShader, layout, ARRAYSIZE(layout), "shader/skinnedModelVS.hlsl")))
	{
		return false;
	}
	// ピクセルシェーダーは普通のモデルと同じもの(テクスチャあり / なし)
	// 骨の行列は定数バッファを前もって作らず、Draw のたびに b3 へ送る
	return SUCCEEDED(Renderer::CreatePixelShader(m_TexturedPixelShader, "shader/staticModelPS.hlsl")) &&
		SUCCEEDED(Renderer::CreatePixelShader(m_UntexturedPixelShader, "shader/litColorPS.hlsl"));
}

int SkinnedModel::AddClip(const std::string& path, const std::string& rootNodeName)
{
	if (!IsLoaded())
	{
		return -1;
	}
	AnimationClip clip;
	std::string log;
	const bool ok = clip.LoadFromFile(path, m_Skeleton, rootNodeName, &log);
	OutputDebugStringA(log.c_str());
	std::cout << log << std::flush;
	if (!ok)
	{
		return -1;
	}
	m_Clips.push_back(std::move(clip));
	return static_cast<int>(m_Clips.size()) - 1;
}

int SkinnedModel::AddTurnClip(const std::string& path, const std::string& rootNodeName)
{
	const int index = AddClip(path, rootNodeName);
	if (index < 0)
	{
		return -1;
	}
	AnimationClip& clip = m_Clips[index];
	if (!clip.ExtractRootYaw(m_Skeleton))
	{
		return index;
	}
	// 回り方を確かめられるように、全体の角度と、時間を 10 等分した各点での角度(度)を出す
	std::ostringstream out;
	out << "  root yaw: total " << clip.GetRootYawTotal() * 57.2958f << " deg, curve:";
	for (int i = 0; i <= 10; ++i)
	{
		out << " " << static_cast<int>(std::lround(clip.SampleRootYaw(clip.GetDuration() * i / 10.0f) * 57.2958f));
	}
	out << "\n";
	OutputDebugStringA(out.str().c_str());
	std::cout << out.str() << std::flush;
	return index;
}

const AnimationClip* SkinnedModel::GetClip(int index) const
{
	return (index >= 0 && index < static_cast<int>(m_Clips.size())) ? &m_Clips[index] : nullptr;
}

// =============================================================================
// 再生
// =============================================================================

void SkinnedModel::Play(int clip, float fadeSeconds, bool loop, bool restart)
{
	if (GetClip(clip) == nullptr)
	{
		return;
	}
	if (clip == m_Current.clip && m_Current.blendCount == 0 && !restart)
	{
		m_Current.loop = loop;
		return; // 同じアニメーションなら続きから
	}

	// 今のアニメーションを「前」に回し、fadeSeconds かけて新しいアニメーションへ混ぜていく
	const bool hadAnimation = m_Current.clip >= 0 || m_Current.blendCount > 0;
	m_Previous = m_Current;
	m_Current = Playback();
	m_Current.clip = clip;
	m_Current.loop = loop;
	m_FadeTime = 0.0f;
	m_FadeDuration = hadAnimation ? (std::max)(fadeSeconds, 0.0f) : 0.0f;
}

void SkinnedModel::PlayBlend(int blendId, const int* clips, const float* weights, const float* rates, int count, float fadeSeconds)
{
	count = (std::min)(count, kMaxBlendClips);
	if (count <= 0)
	{
		return;
	}
	if (m_Current.blendCount == 0 || m_Current.blendId != blendId)
	{
		// 別のアニメーションから切り替える: 今のものを「前」に回して混ぜていく
		const bool hadAnimation = m_Current.clip >= 0 || m_Current.blendCount > 0;
		m_Previous = m_Current;
		m_Current = Playback();
		m_Current.blendId = blendId;
		m_FadeTime = 0.0f;
		m_FadeDuration = hadAnimation ? (std::max)(fadeSeconds, 0.0f) : 0.0f;
	}
	// 同じ混ぜ方なら、時間(1 周の何割か)はそのままで、割合と速さだけを変える
	m_Current.blendCount = count;
	for (int i = 0; i < count; ++i)
	{
		m_Current.blendClips[i] = clips[i];
		m_Current.blendWeights[i] = (std::max)(weights[i], 0.0f);
		m_Current.blendRates[i] = rates != nullptr ? rates[i] : 1.0f;
	}
}

bool SkinnedModel::IsFinished() const
{
	const AnimationClip* clip = GetClip(m_Current.clip);
	return m_Current.blendCount == 0 && clip != nullptr && !m_Current.loop && m_Current.time >= clip->GetDuration();
}

void SkinnedModel::Advance(Playback& playback, float deltaTime) const
{
	if (playback.blendCount > 0)
	{
		// 混ぜて再生: 各アニメーションが 1 秒に進む「1 周の割合」を、混ぜる割合で平均して進める
		float cyclesPerSecond = 0.0f;
		float totalWeight = 0.0f;
		for (int i = 0; i < playback.blendCount; ++i)
		{
			const AnimationClip* clip = GetClip(playback.blendClips[i]);
			if (clip == nullptr || clip->GetDuration() <= 0.0f || playback.blendWeights[i] <= 0.0f)
			{
				continue;
			}
			cyclesPerSecond += playback.blendWeights[i] * playback.blendRates[i] / clip->GetDuration();
			totalWeight += playback.blendWeights[i];
		}
		if (totalWeight > 0.0f)
		{
			playback.time = std::fmod(playback.time + deltaTime * cyclesPerSecond / totalWeight, 1.0f);
			if (playback.time < 0.0f) { playback.time += 1.0f; }
		}
		return;
	}

	const AnimationClip* clip = GetClip(playback.clip);
	if (clip == nullptr || clip->GetDuration() <= 0.0f)
	{
		return;
	}
	playback.time += deltaTime * m_Rate;
	if (playback.loop)
	{
		playback.time = std::fmod(playback.time, clip->GetDuration()); // 最後まで行ったら最初へ
		if (playback.time < 0.0f) { playback.time += clip->GetDuration(); }
	}
	else
	{
		playback.time = (std::min)(playback.time, clip->GetDuration()); // 最後の姿勢で止まる
	}
}

void SkinnedModel::SamplePlayback(const Playback& playback, Pose& out)
{
	out = m_Bind;
	if (playback.blendCount == 0)
	{
		if (const AnimationClip* clip = GetClip(playback.clip))
		{
			clip->Sample(playback.time, out);
		}
		return;
	}

	// 割合のあるアニメーションを順に混ぜる。それまでの割合の合計 total と新しい割合 weight から、
	// 「今までの結果 : 新しいアニメーション = total : weight」になるように混ぜていく
	float total = 0.0f;
	for (int i = 0; i < playback.blendCount; ++i)
	{
		const AnimationClip* clip = GetClip(playback.blendClips[i]);
		const float weight = playback.blendWeights[i];
		if (clip == nullptr || weight <= 0.0f)
		{
			continue;
		}
		const float time = playback.time * clip->GetDuration();
		if (total <= 0.0f)
		{
			clip->Sample(time, out);
		}
		else
		{
			m_PoseC = m_Bind;
			clip->Sample(time, m_PoseC);
			BlendPoses(out, m_PoseC, weight / (total + weight), out);
		}
		total += weight;
	}
}

void SkinnedModel::UpdateAnimation(float deltaTime)
{
	if (!IsLoaded())
	{
		return;
	}

	// ---- 1. 時間を進める ----
	Advance(m_Current, deltaTime);
	const bool previousValid = GetClip(m_Previous.clip) != nullptr || m_Previous.blendCount > 0;
	const bool fading = m_FadeDuration > 0.0f && m_FadeTime < m_FadeDuration && previousValid;
	if (fading)
	{
		Advance(m_Previous, deltaTime);
		m_FadeTime += deltaTime;
	}

	// ---- 2. ポーズを求める(アニメーションが動かさない骨はバインドポーズのまま)----
	SamplePlayback(m_Current, m_PoseB);
	if (fading)
	{
		// 前のアニメーションと混ぜる。割合は 0 → 1 へ、なめらかに(smoothstep)
		SamplePlayback(m_Previous, m_PoseA);
		float t = std::clamp(m_FadeTime / m_FadeDuration, 0.0f, 1.0f);
		t = t * t * (3.0f - 2.0f * t);
		BlendPoses(m_PoseA, m_PoseB, t, m_Pose);
	}
	else
	{
		m_Pose = m_PoseB;
	}

	// ---- 3. 骨の行列 ----
	m_Skeleton.ComputeGlobals(m_Pose, m_Globals);
	m_Skeleton.ComputeSkinMatrices(m_Globals, m_SkinMatrices);
}

bool SkinnedModel::ApplyTwoBoneIK(int upper, int lower, int end,
	const Vector3& target, const Vector3& pole)
{
	if (!IsLoaded())
	{
		return false;
	}
	const bool reached = SolveTwoBoneIK(m_Skeleton, m_Pose, upper, lower, end, target, pole);
	// IK で回した骨と、その先の骨(手・指)の行列を計算し直す
	m_Skeleton.ComputeGlobals(m_Pose, m_Globals);
	m_Skeleton.ComputeSkinMatrices(m_Globals, m_SkinMatrices);
	return reached;
}

void SkinnedModel::OrientBone(int lower, int end, const Matrix& rotation, float forearmShare)
{
	if (!IsLoaded())
	{
		return;
	}
	OrientEndWithForearmTwist(m_Skeleton, m_Pose, lower, end, rotation, forearmShare);
}

DirectX::SimpleMath::Quaternion SkinnedModel::GetLocalRotation(int node) const
{
	if (node >= 0 && node < static_cast<int>(m_Pose.size()))
	{
		return m_Pose[node].rotation;
	}
	return DirectX::SimpleMath::Quaternion();
}

void SkinnedModel::SetLocalRotation(int node, const DirectX::SimpleMath::Quaternion& rotation)
{
	if (node >= 0 && node < static_cast<int>(m_Pose.size()))
	{
		m_Pose[node].rotation = rotation;
	}
}

void SkinnedModel::RotateNodeInModel(int node, const DirectX::SimpleMath::Quaternion& rotation)
{
	if (!IsLoaded() || node < 0 || node >= static_cast<int>(m_Pose.size()))
	{
		return;
	}
	// 今の向き(モデル空間)= ローカルな回転 × 親の向き。
	// 回した後の向き = 今の向き × rotation なので、ローカルな回転 = 回した後の向き × 親の向きの逆
	Vector3 scale;
	Vector3 position;
	Quaternion global;
	Matrix(m_Globals[node]).Decompose(scale, global, position);
	Quaternion parent = Quaternion::Identity;
	const int parentNode = m_Skeleton.GetNodes()[node].parent;
	if (parentNode >= 0)
	{
		Matrix(m_Globals[parentNode]).Decompose(scale, parent, position);
	}
	Quaternion inverseParent;
	parent.Inverse(inverseParent);
	Quaternion local = global * rotation * inverseParent;
	local.Normalize();
	m_Pose[node].rotation = local;
	RefreshBones();
}

void SkinnedModel::MoveNodeInModel(int node, const DirectX::SimpleMath::Vector3& offset)
{
	if (!IsLoaded() || node < 0 || node >= static_cast<int>(m_Pose.size()))
	{
		return;
	}
	// ローカルな位置は親から見た位置なので、モデル空間のずれを親の行列の逆(回転・大きさ)で親から見たずれに直す
	Vector3 localOffset = offset;
	const int parentNode = m_Skeleton.GetNodes()[node].parent;
	if (parentNode >= 0)
	{
		localOffset = Vector3::TransformNormal(offset, m_Globals[parentNode].Invert());
	}
	m_Pose[node].position += localOffset;
	RefreshBones();
}

void SkinnedModel::RefreshBones()
{
	if (!IsLoaded())
	{
		return;
	}
	m_Skeleton.ComputeGlobals(m_Pose, m_Globals);
	m_Skeleton.ComputeSkinMatrices(m_Globals, m_SkinMatrices);
}

const Matrix* SkinnedModel::GetNodeGlobal(int node) const
{
	return (node >= 0 && node < static_cast<int>(m_Globals.size())) ? &m_Globals[node] : nullptr;
}

// =============================================================================
// 描画
// =============================================================================

void SkinnedModel::Draw(Camera* camera)
{
	if (!m_Visible || !IsLoaded() || camera == nullptr ||
		m_Lighting == nullptr || !m_Lighting->Bind())
	{
		return;
	}

	camera->SetCamera();
	Matrix world = GetTransform().GetWorldMatrix();
	Renderer::SetWorldMatrix(&world);

	// 骨の行列を送る。Renderer の行列と同じく、転置してから送る(シェーダーの mul の向きに合わせる)
	Matrix bones[kMaxBones];
	const std::size_t count = (std::min)(m_SkinMatrices.size(), static_cast<std::size_t>(kMaxBones));
	for (std::size_t i = 0; i < count; ++i)
	{
		bones[i] = m_SkinMatrices[i].Transpose();
	}
	Renderer::SetVSConstants(3, bones, sizeof(bones));

	Renderer::SetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);

	for (Mesh& mesh : m_Meshes)
	{
		const Texture* texture =
			mesh.materialIndex < m_Textures.size() ? m_Textures[mesh.materialIndex].get() : nullptr;
		Renderer::SetShaders(&m_VertexShader, texture != nullptr ? &m_TexturedPixelShader : &m_UntexturedPixelShader);
		Renderer::SetTexture(texture);
		mesh.vertexBuffer.SetGPU();
		mesh.indexBuffer.SetGPU();
		Renderer::DrawIndexed(mesh.indexCount, 0, 0);
	}
}
