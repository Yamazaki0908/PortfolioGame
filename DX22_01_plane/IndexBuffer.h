#pragma once

#include <cassert>
#include <vector>
#include <wrl/client.h>

#include "Renderer.h"

// =============================================================================
// インデックスバッファ(32bit)。GPU の速いメモリ(DEFAULT ヒープ)に置く
// =============================================================================
class IndexBuffer {

	Microsoft::WRL::ComPtr<ID3D12Resource> m_Buffer;
	D3D12_INDEX_BUFFER_VIEW m_View{};

public:
	void Create(const std::vector<unsigned int>& indices)
	{
		if (indices.empty())
		{
			return;
		}
		const bool created = Renderer::CreateStaticBuffer(indices.data(), indices.size() * sizeof(unsigned int), m_Buffer);
		assert(created);
		if (!created)
		{
			return;
		}
		m_View.BufferLocation = m_Buffer->GetGPUVirtualAddress();
		m_View.SizeInBytes = static_cast<UINT>(indices.size() * sizeof(unsigned int));
		m_View.Format = DXGI_FORMAT_R32_UINT;
	}

	void SetGPU()
	{
		Renderer::SetIndexBuffer(m_View);
	}
};
