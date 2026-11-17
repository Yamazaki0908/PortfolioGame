#pragma once
#include <cassert>
#include <vector>
#include <wrl/client.h>

#include "Renderer.h"

// =============================================================================
// 頂点バッファ
//
// Create で GPU の速いメモリ(DEFAULT ヒープ)に置く。中身は基本的に変えない。
// Modify を呼ぶと「毎フレーム書き換える頂点」になり、SetGPU のたびに
// そのフレームの一時データ置き場へコピーして使う(デバッグ線のように毎フレーム変わるもの用)。
// =============================================================================
template <typename T> class VertexBuffer {

	Microsoft::WRL::ComPtr<ID3D12Resource> m_Buffer;
	D3D12_VERTEX_BUFFER_VIEW m_View{};
	std::vector<T> m_Dynamic;   // Modify された頂点(毎フレーム送る)
	bool m_IsDynamic = false;

public:
	void Create(const std::vector<T>& vertices)
	{
		if (vertices.empty())
		{
			return;
		}
		const bool created = Renderer::CreateStaticBuffer(vertices.data(), vertices.size() * sizeof(T), m_Buffer);
		assert(created);
		if (!created)
		{
			return;
		}
		m_View.BufferLocation = m_Buffer->GetGPUVirtualAddress();
		m_View.SizeInBytes = static_cast<UINT>(vertices.size() * sizeof(T));
		m_View.StrideInBytes = sizeof(T);
	}

	// GPU にセット
	void SetGPU()
	{
		if (m_IsDynamic)
		{
			D3D12_VERTEX_BUFFER_VIEW view{};
			view.BufferLocation = Renderer::UploadTransient(m_Dynamic.data(), m_Dynamic.size() * sizeof(T), 16);
			view.SizeInBytes = static_cast<UINT>(m_Dynamic.size() * sizeof(T));
			view.StrideInBytes = sizeof(T);
			Renderer::SetVertexBuffer(view);
			return;
		}
		Renderer::SetVertexBuffer(m_View);
	}

	// 頂点を書き換える(次の SetGPU から、この頂点で描く)
	void Modify(const std::vector<T>& vertices)
	{
		m_Dynamic = vertices;
		m_IsDynamic = true;
	}
};
