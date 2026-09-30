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
	m_Scene.AddObject<TestPlane>();
	m_Scene.AddObject<StaticModel>(
		"assets/model/fairytower/FairyTower.fbx");
	m_StaticModel = m_Scene.AddObject<StaticModel>(
		"assets/model/fairytower/FairyTower.fbx");
}

// デストラクタ
Game::~Game()
{

}

// 初期化
void Game::Init()
{
	// 入力システム初期化
	Input::Create();

	// 描画初期化処理
	Renderer::Init();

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

		ImGui::SetNextWindowSize(ImVec2(360.0f, 0.0f), ImGuiCond_FirstUseEver);
		ImGui::Begin("Debug Draw");
		ImGui::Checkbox("Enabled", &m_DebugDrawEnabled);

		ImGui::Text("Sphere");
		ImGui::DragFloat3("Position##Sphere", &m_SpherePosition.x, 0.1f);
		ImGui::DragFloat("Radius##Sphere", &m_SphereRadius, 0.1f, 0.01f, 20.0f);

		ImGui::Text("Cone");
		ImGui::DragFloat3("Apex##Cone", &m_ConeApex.x, 0.1f);
		ImGui::DragFloat3("Direction##Cone", &m_ConeDirection.x, 0.1f);
		ImGui::DragFloat("Height##Cone", &m_ConeHeight, 0.1f, 0.01f, 30.0f);
		ImGui::DragFloat("Radius##Cone", &m_ConeRadius, 0.1f, 0.01f, 20.0f);

		ImGui::Text("Capsule");
		ImGui::DragFloat3("Start##Capsule", &m_CapsuleStart.x, 0.1f);
		ImGui::DragFloat3("End##Capsule", &m_CapsuleEnd.x, 0.1f);
		ImGui::DragFloat("Radius##Capsule", &m_CapsuleRadius, 0.1f, 0.01f, 20.0f);
		ImGui::End();

		if (ImGui::Begin("Lighting"))
		{
			ImGui::DragFloat3("Direction", m_LightDirection, 0.005f);
			ImGui::ColorEdit3("Light color", m_LightColor);
			ImGui::SliderFloat("Ambient",&m_Ambient,0.0f,0.5f);
		}
		ImGui::End();
	}

	if (m_StaticModel != nullptr)
	{
		m_StaticModel->SetLight(
			DirectX::SimpleMath::Vector3(
				m_LightDirection[0],
				m_LightDirection[1],
				m_LightDirection[2]),
			DirectX::SimpleMath::Vector3(
				m_LightColor[0],
				m_LightColor[1],
				m_LightColor[2]),
			m_Ambient);
	}

	// シーン内の全オブジェクトを描画
	m_Scene.Draw(&m_Camera);

	// UIで変更された値からデバッグ形状を生成
	m_DebugDraw.BeginFrame();
	if (m_DebugDrawEnabled)
	{
		m_DebugDraw.AddSphere(
			m_SpherePosition,
			m_SphereRadius,
			DirectX::SimpleMath::Color(1.0f, 0.2f, 0.2f, 1.0f));
		m_DebugDraw.AddCone(
			m_ConeApex,
			m_ConeDirection,
			m_ConeHeight,
			m_ConeRadius,
			DirectX::SimpleMath::Color(0.2f, 1.0f, 0.2f, 1.0f));
		m_DebugDraw.AddCapsule(
			m_CapsuleStart,
			m_CapsuleEnd,
			m_CapsuleRadius,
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


