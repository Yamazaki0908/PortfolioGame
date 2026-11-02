
#include "Renderer.h"
#include "Application.h"


using namespace DirectX::SimpleMath;

//Direct3Dのバージョン
D3D_FEATURE_LEVEL Renderer::m_FeatureLevel = D3D_FEATURE_LEVEL_11_0;

// デバイス＝DirectXの各種機能を作る ※ID3D11で始まるポインタ型の変数は、解放する必要がある
ID3D11Device* Renderer::m_pDevice{};
// コンテキスト＝描画関連を司る機能
ID3D11DeviceContext* Renderer::m_pDeviceContext{};
// スワップチェイン＝ダブルバッファ機能
IDXGISwapChain* Renderer::m_pSwapChain{};
// レンダーターゲット＝描画先を表す機能
ID3D11RenderTargetView* Renderer::m_pRenderTargetView{};
// デプスバッファ
ID3D11DepthStencilView* Renderer::m_pDepthStencilView{};

ID3D11Buffer* Renderer::m_pWorldBuffer{}; // ワールド行列
ID3D11Buffer* Renderer::m_pViewBuffer{}; // ビュー行列
ID3D11Buffer* Renderer::m_pProjectionBuffer{}; // プロジェクション行列

// デプスステンシルステート
ID3D11DepthStencilState* Renderer::m_pDepthStateEnable{};
ID3D11DepthStencilState* Renderer::m_pDepthStateDisable{};

ID3D11BlendState* Renderer::m_pBlendState[MAX_BLENDSTATE]; // ブレンドステート配列
ID3D11BlendState* Renderer::m_pBlendStateATC{}; // 特定のアルファテストとカバレッジ（ATC）用のブレンドステート

//--------------------------------------------------------------------------------------
//初期化処理
//--------------------------------------------------------------------------------------
HRESULT Renderer::Init()
{
	HRESULT hr = S_OK;

	// デバイス、スワップチェーン作成
	DXGI_SWAP_CHAIN_DESC swapChainDesc{};
	swapChainDesc.BufferCount = 1; // バックバッファの数を1に設定（ダブルバッファリング）
	swapChainDesc.BufferDesc.Width = Application::GetWidth(); // バッファの幅をウィンドウサイズに合わせる
	swapChainDesc.BufferDesc.Height = Application::GetHeight(); // バッファの高さをウィンドウサイズに合わせる
	swapChainDesc.BufferDesc.Format = DXGI_FORMAT_R8G8B8A8_UNORM; // バッファのピクセルフォーマットを設定
	swapChainDesc.BufferDesc.RefreshRate.Numerator = 60; // リフレッシュレートを設定（Hz）
	swapChainDesc.BufferDesc.RefreshRate.Denominator = 1;
	swapChainDesc.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT; // バッファの使用用途を設定
	swapChainDesc.OutputWindow = Application::GetWindow(); // スワップチェーンのターゲットウィンドウを設定
	swapChainDesc.SampleDesc.Count = 1; // マルチサンプリングの設定（アンチエイリアスのサンプル数とクオリティ）
	swapChainDesc.SampleDesc.Quality = 0; //同上
	swapChainDesc.Windowed = TRUE; // ウィンドウモード（フルスクリーンではなく、ウィンドウモードで実行）

	// デバイスとスワップチェインを同時に作成する関数の呼び出し
	hr = D3D11CreateDeviceAndSwapChain(NULL,
		D3D_DRIVER_TYPE_HARDWARE, // ドライバータイプ(ハードウェアGPUを使用)
		NULL,               // ソフトウェアラスタライザを指定しないのでNULL
		0,                  // フラグ（D3D11_CREATE_DEVICE_DEBUGなど） 0は何も指定しない
		NULL,               // 機能レベルの配列。NULLならデフォルトの機能レベルセットが使われる
		0,                  // 機能レベルの配列の要素数(NULLなら0でOK)
		D3D11_SDK_VERSION,  // SDKのバージョン 常に「D3D11_SDK_VERSION」を指定
		&swapChainDesc,     // スワップチェーンの設定構造体へのポインタ
		&m_pSwapChain,      // 作成されたスワップチェーンを受け取るポインタ
		&m_pDevice,	        // 作成されたデバイスを受け取るポインタ
		&m_FeatureLevel,    // 作成されたデバイスの機能レベルを受け取る変数へのポインタ
		&m_pDeviceContext); // 作成されたデバイスコンテキストを受け取るポインタ
	if (FAILED(hr)) return hr;

	// レンダーターゲットビュー・デプスステンシルバッファ・デプスステンシルビュー作成
	hr = CreateRenderAndDepthResources();
	if (FAILED(hr)) return hr;

	// ビューポート設定
	D3D11_VIEWPORT viewport{};
	viewport.Width = (FLOAT)Application::GetWidth();   // ビューポートの幅
	viewport.Height = (FLOAT)Application::GetHeight(); // ビューポートの高さ
	viewport.MinDepth = 0.0f;                          // 深度範囲の最小値
	viewport.MaxDepth = 1.0f;                          // 深度範囲の最大値
	viewport.TopLeftX = 0;                             // ビューポートの左上隅のX座標
	viewport.TopLeftY = 0;                             // ビューポートの左上隅のY座標）
	m_pDeviceContext->RSSetViewports(1, &viewport);

	// ラスタライザステート設定
	D3D11_RASTERIZER_DESC rasterizerDesc{};
	rasterizerDesc.FillMode = D3D11_FILL_SOLID; //ソリッド
	//rasterizerDesc.FillMode = D3D11_FILL_WIREFRAME; //ワイヤーフレーム
	rasterizerDesc.CullMode = D3D11_CULL_BACK; //ポリゴン裏をカリング
	//rasterizerDesc.CullMode = D3D11_CULL_FRONT; //ポリゴン表をカリング
	//rasterizerDesc.CullMode = D3D11_CULL_NONE; //カリングしない(裏も表も表示される)
	rasterizerDesc.DepthClipEnable = TRUE;
	rasterizerDesc.MultisampleEnable = FALSE;
	ID3D11RasterizerState* rs{};
	hr = m_pDevice->CreateRasterizerState(&rasterizerDesc, &rs);
	if (FAILED(hr)) return hr;
	m_pDeviceContext->RSSetState(rs);
	rs->Release();

	// ブレンド ステート生成
	D3D11_BLEND_DESC BlendDesc{};
	BlendDesc.AlphaToCoverageEnable = FALSE;                     // アルファ・トゥ・カバレッジを無効化（透明度をカバレッジとして利用しない）
	BlendDesc.IndependentBlendEnable = TRUE;                     // 各レンダーターゲットに対して個別のブレンド設定を有効化
	BlendDesc.RenderTarget[0].BlendEnable = FALSE;               // ブレンドを無効に設定（不透明な描画）
	BlendDesc.RenderTarget[0].SrcBlend = D3D11_BLEND_SRC_ALPHA;  // ソース（描画するピクセル）のアルファ値を使用
	BlendDesc.RenderTarget[0].DestBlend = D3D11_BLEND_INV_SRC_ALPHA; // デスティネーション（既存のピクセル）の逆アルファ値を使用
	BlendDesc.RenderTarget[0].BlendOp = D3D11_BLEND_OP_ADD;      // ソースとデスティネーションを加算する操作
	BlendDesc.RenderTarget[0].SrcBlendAlpha = D3D11_BLEND_ONE;   // ソースのアルファ値をそのまま使用
	BlendDesc.RenderTarget[0].DestBlendAlpha = D3D11_BLEND_ZERO; // デスティネーションのアルファ値を無視
	BlendDesc.RenderTarget[0].BlendOpAlpha = D3D11_BLEND_OP_ADD; // アルファ値に対して加算操作を行う
	BlendDesc.RenderTarget[0].RenderTargetWriteMask = D3D11_COLOR_WRITE_ENABLE_ALL; // レンダーターゲットのカラーチャンネル書き込みマスク
	hr = m_pDevice->CreateBlendState(&BlendDesc, &m_pBlendState[0]);
	if (FAILED(hr)) return hr;

	// ブレンド ステート生成 (アルファ ブレンド用)
	//BlendDesc.AlphaToCoverageEnable = TRUE;
	BlendDesc.RenderTarget[0].BlendEnable = TRUE;
	hr = m_pDevice->CreateBlendState(&BlendDesc, &m_pBlendState[1]);
	if (FAILED(hr)) return hr;

	// ブレンド ステート生成 (加算合成用)
	BlendDesc.RenderTarget[0].DestBlend = D3D11_BLEND_ONE;
	hr = m_pDevice->CreateBlendState(&BlendDesc, &m_pBlendState[2]);
	if (FAILED(hr)) return hr;

	// ブレンド ステート生成 (減算合成用)
	BlendDesc.RenderTarget[0].BlendOp = D3D11_BLEND_OP_REV_SUBTRACT;
	hr = m_pDevice->CreateBlendState(&BlendDesc, &m_pBlendState[3]);
	if (FAILED(hr)) return hr;

	SetBlendState(BS_ALPHABLEND);

	// デプスステンシルステート設定
	D3D11_DEPTH_STENCIL_DESC depthStencilDesc{};
	depthStencilDesc.DepthEnable = TRUE;
	depthStencilDesc.DepthWriteMask = D3D11_DEPTH_WRITE_MASK_ALL;
	depthStencilDesc.DepthFunc = D3D11_COMPARISON_LESS_EQUAL;
	depthStencilDesc.StencilEnable = FALSE;

	hr = m_pDevice->CreateDepthStencilState(&depthStencilDesc, &m_pDepthStateEnable); //深度有効ステート
	if (FAILED(hr)) return hr;

	depthStencilDesc.DepthWriteMask = D3D11_DEPTH_WRITE_MASK_ZERO;
	hr = m_pDevice->CreateDepthStencilState(&depthStencilDesc, &m_pDepthStateDisable); //深度無効ステート
	if (FAILED(hr)) return hr;

	m_pDeviceContext->OMSetDepthStencilState(m_pDepthStateEnable, NULL);

	// サンプラーステート設定
	D3D11_SAMPLER_DESC smpDesc{};
	smpDesc.Filter = D3D11_FILTER_ANISOTROPIC;
	smpDesc.AddressU = D3D11_TEXTURE_ADDRESS_WRAP;
	smpDesc.AddressV = D3D11_TEXTURE_ADDRESS_WRAP;
	smpDesc.AddressW = D3D11_TEXTURE_ADDRESS_WRAP;
	smpDesc.MaxAnisotropy = 4;
	smpDesc.MaxLOD = D3D11_FLOAT32_MAX;

	ID3D11SamplerState* samplerState{};
	hr = m_pDevice->CreateSamplerState(&smpDesc, &samplerState);
	if (FAILED(hr)) return hr;

	m_pDeviceContext->PSSetSamplers(0, 1, &samplerState);
	samplerState->Release();

	// 定数バッファ生成
	D3D11_BUFFER_DESC bufferDesc{};
	bufferDesc.ByteWidth = sizeof(Matrix);
	bufferDesc.Usage = D3D11_USAGE_DEFAULT;
	bufferDesc.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
	bufferDesc.CPUAccessFlags = 0;
	bufferDesc.MiscFlags = 0;
	bufferDesc.StructureByteStride = sizeof(float);

	hr = m_pDevice->CreateBuffer(&bufferDesc, NULL, &m_pWorldBuffer);
	m_pDeviceContext->VSSetConstantBuffers(0, 1, &m_pWorldBuffer);
	if (FAILED(hr)) return hr;

	hr = m_pDevice->CreateBuffer(&bufferDesc, NULL, &m_pViewBuffer);
	m_pDeviceContext->VSSetConstantBuffers(1, 1, &m_pViewBuffer);
	if (FAILED(hr)) return hr;

	hr = m_pDevice->CreateBuffer(&bufferDesc, NULL, &m_pProjectionBuffer);
	m_pDeviceContext->VSSetConstantBuffers(2, 1, &m_pProjectionBuffer);
	if (FAILED(hr)) return hr;

	return S_OK;
}

//--------------------------------------------------------------------------------------
// レンダーターゲットビュー・デプスステンシルバッファ・デプスステンシルビュー作成
//--------------------------------------------------------------------------------------
HRESULT Renderer::CreateRenderAndDepthResources()
{
	// レンダーターゲットビュー作成
	ID3D11Texture2D* renderTarget{};
	HRESULT hr = m_pSwapChain->GetBuffer(0, __uuidof(ID3D11Texture2D), (LPVOID*)&renderTarget);
	if (FAILED(hr)) return hr;
	if (renderTarget != nullptr) hr = m_pDevice->CreateRenderTargetView(renderTarget, NULL, &m_pRenderTargetView);
	// バックバッファの実際のサイズを取得する
	D3D11_TEXTURE2D_DESC backBufferDesc{};
	renderTarget->GetDesc(&backBufferDesc);

	renderTarget->Release();
	if (FAILED(hr)) return hr;

	// デプスステンシルバッファ作成
	// ※（デプスバッファ = 深度バッファ = Zバッファ）→奥行を判定して前後関係を正しく描画できる
	ID3D11Texture2D* depthStencile{};
	D3D11_TEXTURE2D_DESC textureDesc{};
	textureDesc.Width = backBufferDesc.Width;
	textureDesc.Height = backBufferDesc.Height;
	textureDesc.MipLevels = 1;                            // ミップレベルは1（ミップマップは使用しない）
	textureDesc.ArraySize = 1;                            // テクスチャの配列サイズ（通常1）
	textureDesc.Format = DXGI_FORMAT_D16_UNORM;           // フォーマットは16ビットの深度バッファを使用
	textureDesc.SampleDesc.Count = 1;                     // スワップチェーンと同じサンプル設定
	textureDesc.SampleDesc.Quality = 0;                   // 同上
	textureDesc.Usage = D3D11_USAGE_DEFAULT;              // 使用方法はデフォルト（GPUで使用）
	textureDesc.BindFlags = D3D11_BIND_DEPTH_STENCIL;     // 深度ステンシルバッファとして使用
	textureDesc.CPUAccessFlags = 0;                       // CPUからのアクセスは不要
	textureDesc.MiscFlags = 0;                            // その他のフラグは設定なし
	hr = m_pDevice->CreateTexture2D(&textureDesc,NULL, &depthStencile);
	if (FAILED(hr)) return hr;

	// デプスステンシルビュー作成
	D3D11_DEPTH_STENCIL_VIEW_DESC depthStencilViewDesc{};
	depthStencilViewDesc.Format = textureDesc.Format; // デプスステンシルバッファのフォーマットを設定
	depthStencilViewDesc.ViewDimension = D3D11_DSV_DIMENSION_TEXTURE2D; // ビューの次元を2Dテクスチャとして設定（2Dテクスチャ用のデプスステンシルビュー）
	depthStencilViewDesc.Flags = 0; // 特別なフラグは設定しない（デフォルトの動作）
	hr = m_pDevice->CreateDepthStencilView(depthStencile, &depthStencilViewDesc, &m_pDepthStencilView);
	depthStencile->Release();
	if (FAILED(hr)) return hr;

	return S_OK;
}

//--------------------------------------------------------------------------------------
//終了処理
//--------------------------------------------------------------------------------------
void Renderer::Uninit()
{
	if (m_pDeviceContext) m_pDeviceContext->ClearState();

	SAFE_RELEASE(m_pWorldBuffer);
	SAFE_RELEASE(m_pViewBuffer);
	SAFE_RELEASE(m_pProjectionBuffer);

	SAFE_RELEASE(m_pDepthStateEnable);
	SAFE_RELEASE(m_pDepthStateDisable);
	for (int i = 0; i < MAX_BLENDSTATE; i++)
	{
		SAFE_RELEASE(m_pBlendState[i]);
	}
	SAFE_RELEASE(m_pDepthStencilView);
	SAFE_RELEASE(m_pRenderTargetView);
	SAFE_RELEASE(m_pSwapChain);
	SAFE_RELEASE(m_pDeviceContext);
	SAFE_RELEASE(m_pDevice);
}
