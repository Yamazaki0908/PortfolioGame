#include "Renderer.h"
#include "Application.h"

using namespace DirectX::SimpleMath;

void Renderer::DrawStart()
{
	// 画面塗りつぶし色
	float clearColor[4] = { 0.015f, 0.02f, 0.035f, 1.0f };

	// 描画先のキャンバスと使用する深度バッファを指定する
	m_pDeviceContext->OMSetRenderTargets(1, &m_pRenderTargetView, m_pDepthStencilView);
	// 描画先キャンバスを塗りつぶす
	m_pDeviceContext->ClearRenderTargetView(m_pRenderTargetView, clearColor);
	// 深度バッファをリセットする
	m_pDeviceContext->ClearDepthStencilView(m_pDepthStencilView, D3D11_CLEAR_DEPTH, 1.0f, 0);
}

//--------------------------------------------------------------------------------------
//描画終了
//--------------------------------------------------------------------------------------
void Renderer::DrawEnd()
{
	// ダブルバッファの切り替えを行い画面を更新する
	m_pSwapChain->Present(1, 0);
}

//--------------------------------------------------------------------------------------
// 深度ステンシルの有効・無効を設定
//--------------------------------------------------------------------------------------
void Renderer::SetDepthEnable(bool Enable)
{
	if (Enable)
	{
		// 深度テストを有効にするステンシルステートをセット
		m_pDeviceContext->OMSetDepthStencilState(m_pDepthStateEnable, NULL);
	}
	else
	{
		// 深度テストを無効にするステンシルステートをセット
		m_pDeviceContext->OMSetDepthStencilState(m_pDepthStateDisable, NULL);
	}
}

//--------------------------------------------------------------------------------------
// アルファテストとカバレッジ（ATC）の有効・無効を設定
//--------------------------------------------------------------------------------------
void Renderer::SetATCEnable(bool Enable)
{
	// ブレンドファクター（透明度などの調整に使用）
	float blendFactor[4] = { 0.0f, 0.0f, 0.0f, 0.0f };

	if (Enable)
	{
		// アルファテストとカバレッジ (ATC) を有効にするブレンドステートをセット
		m_pDeviceContext->OMSetBlendState(m_pBlendStateATC, blendFactor, 0xffffffff);
	}
	else
	{
		// 通常のブレンドステートをセット
		m_pDeviceContext->OMSetBlendState(m_pBlendState[0], blendFactor, 0xffffffff);
	}
}

//--------------------------------------------------------------------------------------
//
//--------------------------------------------------------------------------------------
void Renderer::SetWorldViewProjection2D()
{
	Matrix world = Matrix::Identity;			// 単位行列にする
	world = world.Transpose();			// 転置
	m_pDeviceContext->UpdateSubresource(m_pWorldBuffer, 0, NULL, &world, 0, 0);

	Matrix view = Matrix::Identity;			// 単位行列にする
	view = view.Transpose();			// 転置
	m_pDeviceContext->UpdateSubresource(m_pViewBuffer, 0, NULL, &view, 0, 0);

	// 2D描画を左上原点にする
	Matrix projection = DirectX::XMMatrixOrthographicOffCenterLH(
		0.0f,
		static_cast<float>(Application::GetWidth()),	// ビューボリュームの最小Ｘ
		static_cast<float>(Application::GetHeight()),	// ビューボリュームの最小Ｙ
		0.0f,											// ビューボリュームの最大Ｙ
		0.0f,
		1.0f);

	projection = projection.Transpose();

	m_pDeviceContext->UpdateSubresource(m_pProjectionBuffer, 0, NULL, &projection, 0, 0);
}

//--------------------------------------------------------------------------------------
// ワールド行列を設定
//--------------------------------------------------------------------------------------
void Renderer::SetWorldMatrix(Matrix* WorldMatrix)
{
	Matrix world;
	world = WorldMatrix->Transpose(); // 転置

	// ワールド行列をGPU側へ送る
	m_pDeviceContext->UpdateSubresource(m_pWorldBuffer, 0, NULL, &world, 0, 0);
}

//--------------------------------------------------------------------------------------
// ビュー行列を設定
//--------------------------------------------------------------------------------------
void Renderer::SetViewMatrix(Matrix* ViewMatrix)
{
	Matrix view;
	view = ViewMatrix->Transpose(); // 転置

	// ビュー行列をGPU側へ送る
	m_pDeviceContext->UpdateSubresource(m_pViewBuffer, 0, NULL, &view, 0, 0);
}

//--------------------------------------------------------------------------------------
// プロジェクション行列を設定
//--------------------------------------------------------------------------------------
void Renderer::SetProjectionMatrix(Matrix* ProjectionMatrix)
{
	Matrix projection;
	projection = ProjectionMatrix->Transpose(); // 転置

	// プロジェクション行列をGPU側へ送る
	m_pDeviceContext->UpdateSubresource(m_pProjectionBuffer, 0, NULL, &projection, 0, 0);
}

//--------------------------------------------------------------------------------------
// ウィンドウをリサイズして画面の縦横比を維持する
//--------------------------------------------------------------------------------------
HRESULT Renderer::ResizeWindow(int width, int height)
{
	// スワップチェインが存在しない場合は処理しない
	if (!m_pSwapChain)return S_FALSE;
	// サイズ0ではバッファを作れず、後のアスペクト比計算も0除算になる
	if (width <= 0 || height <= 0) return S_FALSE;

	// ビューを解放する前に、描画先のバインドを解除する
	m_pDeviceContext->OMSetRenderTargets(0, nullptr, nullptr);

	// 既存のレンダーターゲットビューを解放
	if (m_pRenderTargetView) {
		m_pRenderTargetView->Release();
		m_pRenderTargetView = nullptr;
	}

	// 既存のデプスステンシルビューを解放
	if (m_pDepthStencilView) {
		m_pDepthStencilView->Release();
		m_pDepthStencilView = nullptr;
	}
	// スワップチェインのバッファサイズを新しいウィンドウサイズに合わせて変更
	HRESULT resizeResult = m_pSwapChain->ResizeBuffers(0, width, height, DXGI_FORMAT_UNKNOWN, 0);

	// 失敗しても描画先を失わないよう、ビューは必ず作り直す
	HRESULT hr = CreateRenderAndDepthResources();
	if (FAILED(hr)) return hr;

	if (FAILED(resizeResult))
	{
		OutputDebugStringA("ResizeBuffers failed\n");
		return resizeResult;
	}

	// ウィンドウとターゲットのアスペクト比を比較してビューポートを調整
	float windowAspect = (float)width / (float)height;
	float targetAspect = (float)Application::GetWidth() / (float)Application::GetHeight();

	D3D11_VIEWPORT vi = {};

	if (windowAspect > targetAspect) {
		// ウィンドウが横長の場合は高さに合わせて幅を調整
		vi.Height = (float)height;
		vi.Width = height * targetAspect;
		vi.TopLeftX = (width - vi.Width) / 2.0f;
		vi.TopLeftY = 0.0f;
	}
	else {
		// ウィンドウが縦長の場合は幅に合わせて高さを調整
		vi.Width = (float)width;
		vi.Height = width / targetAspect;
		vi.TopLeftX = 0.0f;
		vi.TopLeftY = (height - vi.Height) / 2.0f;
	}
	vi.MinDepth = 0.0f;
	vi.MaxDepth = 1.0f;

	// ビューポートを設定
	m_pDeviceContext->RSSetViewports(1, &vi);

	return S_OK;
}

//--------------------------------------------------------------------------------------
// シェーダーをファイル拡張子に合わせてコンパイル
//--------------------------------------------------------------------------------------
