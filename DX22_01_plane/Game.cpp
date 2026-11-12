#include "Game.h"
#include "Application.h"
#include "BoxObject.h"
#include "Enemy.h"
#include "Player.h"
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
	m_Tower = m_Scene.AddObject<StaticModel>(
		"assets/model/fairytower/FairyTower.fbx", &m_Lighting);
	BuildTestLevel();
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
	// デバッグ画面を日本語で表示するため、Windows の日本語フォントを読み込む
	GameDebugUI::LoadJapaneseFont(16.0f);
	const bool imguiWin32Initialized = ImGui_ImplWin32_Init(Application::GetWindow());
	const bool imguiDx11Initialized = ImGui_ImplDX11_Init(
		Renderer::GetDevice(),
		Renderer::GetDeviceContext());
	m_ImGuiInitialized = imguiWin32Initialized && imguiDx11Initialized;

	// カメラ初期化
	m_Camera.Init();

	// シーン内のオブジェクトを初期化
	m_Scene.Init();

	// 塔の大きさはモデルを読み込むまで分からないので、ここで当たり判定の箱を追加する。
	// (モデルの全頂点を囲む箱なので、丸い塔の角の付近は見た目より少し大きい)
	DirectX::SimpleMath::Vector3 towerMin;
	DirectX::SimpleMath::Vector3 towerMax;
	if (m_Tower != nullptr && m_Tower->GetWorldBounds(towerMin, towerMax))
	{
		AABB towerBox;
		towerBox.min = towerMin;
		towerBox.max = towerMax;
		m_Collision.AddBox(towerBox);
	}

	// 当たり判定がすべてそろったので、敵の大きさで通れる地点どうしをつなぐ
	if (m_Enemy != nullptr)
	{
		m_Waypoints.Build(m_Collision, m_Enemy->GetAgent(), kWaypointLinkDistance);
	}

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
	// プレイヤーはカメラから見た向きで動く。ImGui に文字を入力している間は操作を止める。
	if (m_Player != nullptr)
	{
		m_Player->SetMoveBasis(m_Camera.GetForward());
		m_Player->SetInputEnabled(
			!(m_ImGuiInitialized && ImGui::GetIO().WantCaptureKeyboard));
	}

	m_Scene.Update();

	// デバッグ表示用: プレイヤーの目から正面へレイを飛ばし、何に当たるかを調べる
	if (m_Player != nullptr)
	{
		m_ForwardRayHit = m_Collision.Raycast(
			m_Player->GetEyePosition(),
			m_Player->GetFacing(),
			kForwardRayLength,
			&m_ForwardHit);
	}

	UpdateFollowCamera();

	// ライト(懐中電灯の位置など)をこのフレームの状態に合わせる
	UpdateLighting();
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
		if (m_Player != nullptr)
		{
			m_DebugUI.DrawPlayer(
				*m_Player, m_ForwardRayHit ? &m_ForwardHit : nullptr);
		}
		if (m_Enemy != nullptr)
		{
			m_DebugUI.DrawEnemy(*m_Enemy, m_Waypoints);
		}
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
	// 当たり判定の箱(黄色)、プレイヤー、正面のレイ(当たったら赤、何もなければ灰色)
	const auto& playerView = m_DebugUI.GetPlayerViewSettings();
	if (playerView.showColliders)
	{
		for (const AABB& box : m_Collision.GetBoxes())
		{
			m_DebugDraw.AddBox(box.min, box.max,
				DirectX::SimpleMath::Color(1.0f, 0.85f, 0.2f, 1.0f));
		}
	}
	if (m_Player != nullptr)
	{
		m_Player->AddDebugShapes(m_DebugDraw);
		if (playerView.showForwardRay)
		{
			const DirectX::SimpleMath::Vector3 origin = m_Player->GetEyePosition();
			const DirectX::SimpleMath::Vector3 end = m_ForwardRayHit
				? m_ForwardHit.point
				: origin + m_Player->GetFacing() * kForwardRayLength;
			const DirectX::SimpleMath::Color rayColor = m_ForwardRayHit
				? DirectX::SimpleMath::Color(1.0f, 0.2f, 0.2f, 1.0f)
				: DirectX::SimpleMath::Color(0.6f, 0.6f, 0.6f, 1.0f);
			m_DebugDraw.AddLine(origin, end, rayColor);
			if (m_ForwardRayHit)
			{
				m_DebugDraw.AddSphere(end, 0.08f, rayColor, 8, 4);
			}
		}
	}

	// ウェイポイント(水色)と、敵(視界・経路・警戒度)
	const auto& enemyView = m_DebugUI.GetEnemyViewSettings();
	if (enemyView.showWaypoints)
	{
		m_Waypoints.AddDebugShapes(m_DebugDraw);
	}
	if (m_Enemy != nullptr)
	{
		m_Enemy->AddDebugShapes(m_DebugDraw, enemyView.showPath, enemyView.showVision);
	}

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

// テスト用の部屋: 外周の壁、沿って滑る障害物、しゃがまないと通れない低い梁。
// 箱は BoxObject で作るので、見た目と当たり判定が同じ箱になる。
void Game::BuildTestLevel()
{
	using DirectX::SimpleMath::Color;
	using DirectX::SimpleMath::Vector3;

	// min と max から AABB を作る小さな関数(ラムダ式)
	auto makeBox = [](const Vector3& min, const Vector3& max)
	{
		AABB box;
		box.min = min;
		box.max = max;
		return box;
	};
	// 見える箱を置き、同じ箱を当たり判定にも登録する
	auto addBox = [&](const Vector3& min, const Vector3& max, const Color& color)
	{
		m_Scene.AddObject<BoxObject>(makeBox(min, max), color, &m_Lighting, &m_Collision);
	};

	// 床の当たり判定(見た目は TestPlane。20 x 20 の広さで、上の面が y = 0)
	m_Collision.AddBox(makeBox(Vector3(-10.0f, -1.0f, -10.0f), Vector3(10.0f, 0.0f, 10.0f)));

	const Color wallColor(0.55f, 0.55f, 0.6f, 1.0f);
	const Color propColor(0.6f, 0.45f, 0.3f, 1.0f);
	const float wallHeight = 3.0f;

	// 外周の壁(北・南・西・東)。高さ 3、厚さ 0.4
	addBox(Vector3(-10.0f, 0.0f, 9.6f), Vector3(10.0f, wallHeight, 10.0f), wallColor);
	addBox(Vector3(-10.0f, 0.0f, -10.0f), Vector3(10.0f, wallHeight, -9.6f), wallColor);
	addBox(Vector3(-10.0f, 0.0f, -9.6f), Vector3(-9.6f, wallHeight, 9.6f), wallColor);
	addBox(Vector3(9.6f, 0.0f, -9.6f), Vector3(10.0f, wallHeight, 9.6f), wallColor);

	// 部屋の真ん中は塔が占めている(x と z が約 -4.3?4.3)ので、
	// 障害物はその周りの空いている場所に置く。

	// 柱(天井まで)と低い木箱(しゃがむと裏に隠れられる高さ 0.9)
	addBox(Vector3(-7.5f, 0.0f, 5.0f), Vector3(-6.0f, wallHeight, 6.5f), wallColor);
	addBox(Vector3(-8.0f, 0.0f, -7.0f), Vector3(-5.0f, 0.9f, -6.0f), propColor);

	// 東側のしゃがみ通路: 梁の下の面は高さ 1.2。立った身長(1.8)より低く、
	// しゃがんだ身長(1.0)より高いので、しゃがまないと通れない。
	// 内側の柱と塔の間にはすき間がないので、通るには梁の下をくぐるしかない。
	addBox(Vector3(4.6f, 0.0f, 1.0f), Vector3(5.0f, 1.2f, 3.0f), propColor);
	addBox(Vector3(9.2f, 0.0f, 1.0f), Vector3(9.6f, 1.2f, 3.0f), propColor);
	addBox(Vector3(4.6f, 1.2f, 1.0f), Vector3(9.6f, 1.6f, 3.0f), propColor);

	// プレイヤーは部屋の南側からスタート
	m_Player = m_Scene.AddObject<Player>(&m_Collision, Vector3(0.0f, 0.0f, -7.0f));

	// 塔の周りの空いた床に置くウェイポイント。しゃがみ通路は敵には低すぎて通れないので、
	// 東側の北と南を行き来するときは、西側をぐるっと回る道になる(A* の確認用)。
	const Vector3 waypoints[] =
	{
		{ -8.8f, 0.0f, -8.4f }, { -3.0f, 0.0f, -8.0f }, { 3.0f, 0.0f, -8.0f }, { 7.5f, 0.0f, -7.5f },
		{ -8.8f, 0.0f, -4.5f }, { -6.8f, 0.0f, -2.0f }, { -6.8f, 0.0f, 2.5f },
		{ -8.6f, 0.0f, 5.7f }, { -5.2f, 0.0f, 5.7f },
		{ -8.0f, 0.0f, 8.4f }, { -3.0f, 0.0f, 8.0f }, { 3.0f, 0.0f, 8.0f }, { 7.5f, 0.0f, 7.5f },
		{ 7.5f, 0.0f, 4.5f }, { 7.5f, 0.0f, -0.5f },
	};
	for (const Vector3& point : waypoints)
	{
		m_Waypoints.AddNode(point);
	}

	// 敵は北東からスタートし、北東 -> 南東 -> 北西 の順に巡回する。
	// プレイヤーより後に追加するので、Update ではプレイヤーが動いた後の位置を見る。
	m_Enemy = m_Scene.AddObject<Enemy>(&m_Collision, &m_Waypoints, Vector3(7.5f, 0.0f, 6.0f));
	// 敵はプレイヤーを見張り、明るさの計算にシーンのライトを使う
	m_Enemy->SetTargets(m_Player, &m_Lighting);
	m_Enemy->SetPatrolRoute({
		Vector3(7.5f, 0.0f, 6.0f),
		Vector3(7.5f, 0.0f, -3.0f),
		Vector3(-8.5f, 0.0f, 7.5f),
	});
}

// プレイヤーの後ろ上からついていくカメラ。W5 で部屋ごとのカメラに置き換えるまでの仮のもの。
// ImGui でカメラを手動で動かしているとき、または追従をオフにしたときは何もしない。
void Game::UpdateFollowCamera()
{
	const auto& view = m_DebugUI.GetPlayerViewSettings();
	if (m_Player == nullptr || !view.followCamera ||
		m_DebugUI.GetCameraSettings().editPose)
	{
		return;
	}

	const DirectX::SimpleMath::Vector3 target =
		m_Player->GetTransform().position + DirectX::SimpleMath::Vector3(0.0f, 1.0f, 0.0f);
	// 注視点(プレイヤーの腰あたり)から、後ろ(-z)へ distance、上へ height 離れた位置から見る
	const DirectX::SimpleMath::Vector3 eye = target +
		DirectX::SimpleMath::Vector3(0.0f, view.cameraHeight, -view.cameraDistance);
	m_Camera.SetPose(eye, target);
}

// ライトの設定を ImGui の値とプレイヤーの懐中電灯から決める。
// Update の中で呼ぶので、敵の明るさ判定(SceneLighting::SampleBrightness)と
// 画面の描画が同じライトの状態を使う。
void Game::UpdateLighting()
{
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
	bool flashOn = lighting.flashEnabled;

	// 懐中電灯の持ち主: プレイヤー(F キーで点灯・消灯)> カメラ > ImGui の位置
	if (lighting.flashHeldByPlayer && m_Player != nullptr)
	{
		flashPosition = m_Player->GetFlashlightPosition();
		flashDirection = m_Player->GetFlashlightDirection();
		flashOn = flashOn && m_Player->IsFlashlightOn();
	}
	else if (lighting.flashFollowCamera)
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
	m_Lighting.SetFlashEnabled(flashOn);
}