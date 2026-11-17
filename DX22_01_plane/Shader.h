#pragma once
#include <string>

#include "Renderer.h"

// =============================================================================
// Shader(頂点シェーダー + ピクセルシェーダーの組)
//
// 頂点の並びは VERTEX_3D(位置・法線・色・UV)。SetGPU で Renderer の「今のシェーダー」にする。
// DirectX 12 では、実際に GPU に設定されるのは Draw のとき(PSO として)。
// =============================================================================
class Shader {
public:
	void Create(std::string vs, std::string ps);
	void SetGPU();
	const VertexShader& GetVertexShader() const { return m_VertexShader; }
private:
	VertexShader m_VertexShader;
	PixelShader m_PixelShader;
};
