#include "Shader.h"

//=======================================
// Shader 作成
//=======================================
void Shader::Create(std::string vs, std::string ps)
{
	// 頂点データの並び(VERTEX_3D と同じ順番・同じ型)
	static const D3D12_INPUT_ELEMENT_DESC layout[] =
	{
		{ "POSITION", 0, DXGI_FORMAT_R32G32B32_FLOAT,    0, D3D12_APPEND_ALIGNED_ELEMENT, D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0 },
		{ "NORMAL",   0, DXGI_FORMAT_R32G32B32_FLOAT,    0, D3D12_APPEND_ALIGNED_ELEMENT, D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0 },
		{ "COLOR",    0, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, D3D12_APPEND_ALIGNED_ELEMENT, D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0 },
		{ "TEXCOORD", 0, DXGI_FORMAT_R32G32_FLOAT,       0, D3D12_APPEND_ALIGNED_ELEMENT, D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0 },
	};

	if (FAILED(Renderer::CreateVertexShader(m_VertexShader, layout, ARRAYSIZE(layout), vs.c_str())))
	{
		MessageBoxA(nullptr, "CreateVertexShader error", "error", MB_OK);
		return;
	}
	if (FAILED(Renderer::CreatePixelShader(m_PixelShader, ps.c_str())))
	{
		MessageBoxA(nullptr, "CreatePixelShader error", "error", MB_OK);
		return;
	}
}

//=======================================
// このシェーダーで描くようにする
//=======================================
void Shader::SetGPU()
{
	Renderer::SetShaders(&m_VertexShader, &m_PixelShader);
}
