#include "Game.h"
#include "Application.h"
#include "Renderer.h"
#include "StaticModel.h"
#include "TestPlane.h"
#include "input.h"
#include "imgui.h"
#include "imgui_impl_dx11.h"
#include "imgui_impl_win32.h"

// コンストラクタ
Game::Game()
{
	// シーンの構成はGameの初期化時ではなく、オブジェクト生成時に決める
	// GPUリソースの生成はScene::Init()で行うため、ここでは生成だけに留める
	m_Scene.AddObject<TestPlane>(&m_Lighting);
	m_Scene.AddObject<StaticModel>(
		"assets/model/fairytower/FairyTower.fbx", &m_Lighting);
}

// デストラクタ
Game::~Game()
{

}

// 初期化
bool Game::Init()
{
	// 入力システム初期化
	Input::Create();

	// 描画初期化処理
	if (FAILED(Renderer::Init()))
	{
		OutputDebugStringA("Renderer initialization failed\n");
		return false;
	}
	if (!m_Lighting.Init())
	{
		return false;
	}

	// ImGui初期化。Win32は入力、DX11は描画を担当する
	IMGUI_CHECKVERSION();
	ImGui::CreateContext();
	ImGui::StyleColorsDark();
	const bool imguiWin32Initialized = ImGui_ImplWin32_Init(Application::GetWindow());
	const bool imguiDx11Initialized = ImGui_ImplDX11_Init(
		Renderer::GetDevice(),
		Renderer::GetDeviceContext());
	m_ImGuiInitialized = imguiWin32Initialized && imguiDx11Initialized;

	// カメラ初期化
	m_Camera.Init();

	// シーン内のオブジェクトを初期化
	m_Scene.Init();

	// デバッグ描画初期化
	m_DebugDraw.Init();

	return true;
}

// 更新
void Game::Update()
{
	// 入力状態を前フレームから更新
	// カメラやプレイヤーなど、各オブジェクトが最新の入力を参照できるようにする
	Input::Update();

	// カメラ更新
	m_Camera.Update();

	// シーン内の全オブジェクトを更新
	m_Scene.Update();
}

// 描画
void Game::Draw()
{
	// 描画前処理
	Renderer::DrawStart();

	if (m_ImGuiInitialized)
	{
		// ImGuiの1フレームを開始
		ImGui_ImplDX11_NewFrame();
		ImGui_ImplWin32_NewFrame();
		ImGui::NewFrame();

		m_DebugUI.Draw();
	}

	const auto& cameraDebug = m_DebugUI.GetCameraSettings();
	if (cameraDebug.editPose)
	{
		m_Camera.SetPose(
			DirectX::SimpleMath::Vector3(
				cameraDebug.position[0],
				cameraDebug.position[1],
				cameraDebug.position[2]),
			DirectX::SimpleMath::Vector3(
				cameraDebug.target[0],
				cameraDebug.target[1],
				cameraDebug.target[2]));
	}

	const auto& lighting = m_DebugUI.GetLightingSettings();
	m_Lighting.SetLight(
		DirectX::SimpleMath::Vector3(
			lighting.direction[0],
			lighting.direction[1],
			lighting.direction[2]),
		DirectX::SimpleMath::Vector3(
			lighting.color[0],
			lighting.color[1],
			lighting.color[2]),
		lighting.ambient);

	DirectX::SimpleMath::Vector3 flashPosition(
		lighting.flashPosition[0],
		lighting.flashPosition[1],
		lighting.flashPosition[2]);
	DirectX::SimpleMath::Vector3 flashDirection(
		lighting.flashDirection[0],
		lighting.flashDirection[1],
		lighting.flashDirection[2]);

	if (lighting.flashFollowCamera)
	{
		flashPosition = m_Camera.GetPosition();
		flashDirection = m_Camera.GetForward();
	}

	m_Lighting.SetFlashPosition(flashPosition);
	m_Lighting.SetFlashDirection(flashDirection);
	m_Lighting.SetFlashRange(lighting.flashRange);
	m_Lighting.SetFlashConeAngles(
		lighting.flashInnerAngleDeg,
		lighting.flashOuterAngleDeg);
	m_Lighting.SetFlashEnabled(lighting.flashEnabled);

	// シーン内の全オブジェクトを描画
	m_Scene.Draw(&m_Camera);

	// UIで変更された値からデバッグ形状を生成
	const auto& debug = m_DebugUI.GetDebugDrawSettings();
	m_DebugDraw.BeginFrame();
	if (debug.enabled)
	{
		m_DebugDraw.AddSphere(
			debug.spherePosition,
			debug.sphereRadius,
			DirectX::SimpleMath::Color(1.0f, 0.2f, 0.2f, 1.0f));
		m_DebugDraw.AddCone(
			debug.coneApex,
			debug.coneDirection,
			debug.coneHeight,
			debug.coneRadius,
			DirectX::SimpleMath::Color(0.2f, 1.0f, 0.2f, 1.0f));
		m_DebugDraw.AddCapsule(
			debug.capsuleStart,
			debug.capsuleEnd,
			debug.capsuleRadius,
			DirectX::SimpleMath::Color(0.2f, 0.6f, 1.0f, 1.0f));
	}

	// デバッグ描画
	m_DebugDraw.Draw(&m_Camera);

	if (m_ImGuiInitialized)
	{
		// 3D描画の上にImGuiを重ねて表示
		ImGui::Render();
		ImGui_ImplDX11_RenderDrawData(ImGui::GetDrawData());
	}

	// 描画後処理
	Renderer::DrawEnd();
}

// 終了処理
void Game::Uninit()
{
	// カメラ終了処理
	m_Camera.Uninit();

	// シーン内のオブジェクトを終了
	m_Scene.Uninit();
	m_Lighting.Uninit();

	// デバッグ描画終了処理
	m_DebugDraw.Uninit();

	// ImGuiはRendererのデバイスを使うため、Rendererより先に終了する
	if (m_ImGuiInitialized)
	{
		ImGui_ImplDX11_Shutdown();
		ImGui_ImplWin32_Shutdown();
		ImGui::DestroyContext();
		m_ImGuiInitialized = false;
	}

	// 描画終了処理
	Renderer::Uninit();

	// 入力システム終了処理
	Input::Release();
}


