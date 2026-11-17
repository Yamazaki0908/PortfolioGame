#include	"TestPlane.h"

#include <Windows.h>

using namespace DirectX::SimpleMath;

TestPlane::TestPlane(SceneLighting* lighting)
	: m_Lighting(lighting)
{
}

//=======================================
// 初期化処理
//=======================================
void TestPlane::Init()
{
	// 頂点データ
	m_Vertices.resize(4);

	m_Vertices[0].position = Vector3(-10,  0,  10);
	m_Vertices[1].position = Vector3( 10,  0,  10);
	m_Vertices[2].position = Vector3(-10,  0, -10);
	m_Vertices[3].position = Vector3( 10,  0, -10);

	m_Vertices[0].color = Color(1, 1, 1, 1);
	m_Vertices[1].color = Color(1, 1, 1, 1);
	m_Vertices[2].color = Color(1, 1, 1, 1);
	m_Vertices[3].color = Color(1, 1, 1, 1);

	for (auto& vertex : m_Vertices)
	{
		vertex.normal = Vector3(0.0f, 1.0f, 0.0f);
	}

	// サンプラーは繰り返し(WRAP)なので、0〜4 にすると床の画像が 4 回並ぶ
	m_Vertices[0].uv = Vector2(0.0f, 4.0f);
	m_Vertices[1].uv = Vector2(4.0f, 4.0f);
	m_Vertices[2].uv = Vector2(0.0f, 0.0f);
	m_Vertices[3].uv = Vector2(4.0f, 0.0f);

	// 頂点バッファ生成
	m_VertexBuffer.Create(m_Vertices);

	// インデックスデータ
	m_Indices = { 0, 1, 2, 3 };

	// インデックスバッファ生成
	m_IndexBuffer.Create(m_Indices);

	// シェーダー
	m_Shader.Create("shader/staticModelVS.hlsl", "shader/staticModelPS.hlsl");
	m_UntexturedShader.Create("shader/staticModelVS.hlsl", "shader/litColorPS.hlsl");

	if (FAILED(Renderer::CreateTextureFromFile(L"assets/texture/field002.jpg", m_Texture)))
	{
		OutputDebugStringA("Floor texture load failed; using lit color fallback\n");
	}
}

//=======================================
// 更新処理
//=======================================
void TestPlane::Update()
{
}

//=======================================
// 描画処理
//=======================================
void TestPlane::Draw(Camera* cam)
{
	if (cam == nullptr || m_Lighting == nullptr || !m_Lighting->Bind())
	{
		return;
	}

	// カメラを選択する
	cam->SetCamera();

	// Transform からワールド行列を作成
	Matrix worldmtx = GetTransform().GetWorldMatrix();
	Renderer::SetWorldMatrix(&worldmtx);

	// 4 頂点を三角形の帯(ストリップ)として描く
	Renderer::SetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLESTRIP);

	if (m_Texture)
	{
		m_Shader.SetGPU();
	}
	else
	{
		m_UntexturedShader.SetGPU();
	}
	Renderer::SetTexture(m_Texture.get());
	m_VertexBuffer.SetGPU();
	m_IndexBuffer.SetGPU();

	Renderer::DrawIndexed(static_cast<UINT>(m_Indices.size()), 0, 0);
}

//=======================================
// 終了処理
//=======================================
void TestPlane::Uninit()
{
	m_Texture.reset();
}
