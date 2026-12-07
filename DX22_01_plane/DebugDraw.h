#pragma once

#include <cstddef>
#include <vector>

#include "Camera.h"
#include "Shader.h"
#include "VertexBuffer.h"

// =============================================================================
// デバッグ描画(線で描く図形)
//
// 線・球・コーン・箱・カプセルを、毎フレーム Add〜 で集めて、Draw でまとめて
// 1 回で描く(線のリスト)。当たり判定や敵の視界など、目に見えないものを確かめるのに使う。
//
// 使い方(毎フレーム): BeginFrame → AddLine / AddSphere など → Draw
// =============================================================================
class DebugDraw
{
private:
	// 1 フレームに描ける頂点の最大数(線 1 本 = 2 頂点)。超えた分は描かれない。
	static constexpr std::size_t MaxVertexCount = 32768; // 部屋と敵が増えても線があふれないように多めに

	std::vector<VERTEX_3D> m_LineVertices; // 今フレームに集めた線の頂点
	VertexBuffer<VERTEX_3D> m_VertexBuffer;
	Shader m_Shader;
	bool m_Initialized = false;

public:
	void Init();
	void Uninit();

	// 前のフレームの線を消す(毎フレームの最初に呼ぶ)
	void BeginFrame();
	void AddLine(const DirectX::SimpleMath::Vector3& start,
		const DirectX::SimpleMath::Vector3& end,
		const DirectX::SimpleMath::Color& color);

	// segments = 横方向の分割数、rings = 縦方向の分割数(多いほどなめらかで重い)
	void AddSphere(const DirectX::SimpleMath::Vector3& center,
		float radius,
		const DirectX::SimpleMath::Color& color,
		int segments = 16,
		int rings = 8);

	// apex(頂点)から direction の向きへ height の長さで広がり、底の半径が radius のコーン
	void AddCone(const DirectX::SimpleMath::Vector3& apex,
		const DirectX::SimpleMath::Vector3& direction,
		float height,
		float radius,
		const DirectX::SimpleMath::Color& color,
		int segments = 16);

	// 軸にそろった箱の 12 本の辺
	void AddBox(const DirectX::SimpleMath::Vector3& min,
		const DirectX::SimpleMath::Vector3& max,
		const DirectX::SimpleMath::Color& color);

	// 線分 start〜end を radius だけ太らせたカプセル
	void AddCapsule(const DirectX::SimpleMath::Vector3& start,
		const DirectX::SimpleMath::Vector3& end,
		float radius,
		const DirectX::SimpleMath::Color& color,
		int segments = 16,
		int hemisphereRings = 4);

	// 集めた線をまとめて描く
	void Draw(Camera* camera);
};
