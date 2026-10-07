#include	"TestPlane.h"

#include <WICTextureLoader.h>
#include <Windows.h>

using namespace DirectX::SimpleMath;

TestPlane::TestPlane(SceneLighting* lighting)
	: m_Lighting(lighting)
{
}

//=======================================
//初期化処理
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

	// The sampler wraps, so 0..4 tiles the existing floor texture four times.
	m_Vertices[0].uv = Vector2(0.0f, 4.0f);
	m_Vertices[1].uv = Vector2(4.0f, 4.0f);
	m_Vertices[2].uv = Vector2(0.0f, 0.0f);
	m_Vertices[3].uv = Vector2(4.0f, 0.0f);

	// 頂点バッファ生成
	m_VertexBuffer.Create(m_Vertices);

	// インデックデータ
	m_Indices.resize(4);

	m_Indices[0] = 0;
	m_Indices[1] = 1;
	m_Indices[2] = 2;
	m_Indices[3] = 3;

	// インデックスバッファ生成
	m_IndexBuffer.Create(m_Indices);

	// シェーダオブジェクト生成
	m_Shader.Create("shader/staticModelVS.hlsl", "shader/staticModelPS.hlsl");
	m_UntexturedShader.Create(
		"shader/staticModelVS.hlsl", "shader/litColorPS.hlsl");

	const HRESULT textureResult = DirectX::CreateWICTextureFromFile(
		Renderer::GetDevice(),
		L"assets/texture/field002.jpg",
		nullptr,
		m_Texture.GetAddressOf());
	if (FAILED(textureResult))
	{
		OutputDebugStringA("Floor texture load failed; using lit color fallback\n");
	}
}

//=======================================
//更新処理
//=======================================
void TestPlane::Update()
{

}

//=======================================
//描画処理
//=======================================
void TestPlane::Draw(Camera* cam)
{
	if (cam == nullptr || m_Lighting == nullptr || !m_Lighting->Bind())
	{
		return;
	}

	//カメラを選択する
	cam->SetCamera();

	// Transformからワールド行列を作成
	Matrix worldmtx = GetTransform().GetWorldMatrix();
	Renderer::SetWorldMatrix(&worldmtx); // GPUにセット

	// 描画の処理
	ID3D11DeviceContext* devicecontext;
	devicecontext = Renderer::GetDeviceContext();

	// トポロジーをセット（プリミティブタイプ）
	devicecontext->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLESTRIP);

	ID3D11ShaderResourceView* texture = m_Texture.Get();
	if (texture != nullptr)
	{
		m_Shader.SetGPU();
	}
	else
	{
		m_UntexturedShader.SetGPU();
	}
	devicecontext->PSSetShaderResources(0, 1, &texture);
	m_VertexBuffer.SetGPU();
	m_IndexBuffer.SetGPU();

	devicecontext->DrawIndexed(
		(UINT)m_Indices.size(),	// 描画するインデックス数
		0,					// 最初のインデックスバッファの位置
		0);
}

//=======================================
//終了処理
//=======================================
void TestPlane::Uninit()
{
	m_Texture.Reset();
}
