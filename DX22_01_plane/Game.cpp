#include "Game.h"
#include "Application.h"
#include "BoxObject.h"
#include "CharacterBody.h"
#include "Enemy.h"
#include "Player.h"
#include "Renderer.h"
#include "SkinnedModel.h"
#include "StaticModel.h"
#include "FlashlightProp.h"
#include "HolsterProp.h"
#include "input.h"
#include "imgui.h"
#include "imgui_impl_dx12.h"
#include "imgui_impl_win32.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <random>
#include <string>

namespace
{
	// Application は Update を 60Hz 固定で呼ぶ
	constexpr float kDeltaTime = 1.0f / 60.0f;
	// 懐中電灯の跳ね返りが、当たった壁の位置へ追いつく速さ
	constexpr float kBounceFollowRate = 12.0f;
	// 光の模様と距離の 2 乗の弱まりを入れる前の、懐中電灯の強さ(光の筋の明るさをこれに合わせて小さくした)
	constexpr float kFlashIntensityBefore = 2.0f;
	// 自動露出で明るさを測るレイの長さ(m)
	constexpr float kExposureRayLength = 20.0f;
	// 一番近い敵がこの距離(m)より近いと、怖さで手が震えはじめる(kFearNear で最大)
	constexpr float kFearFar = 6.0f;
	constexpr float kFearNear = 1.5f;

	// ライトで照らす点を探すとき、カメラの正面にレイを飛ばす長さ(何にも当たらなければこの距離の点)
	constexpr float kAimDistance = 30.0f;
	constexpr float kPi = 3.14159265f;

	// 角度を -π から π の間に収める
	float WrapAngle(float angle)
	{
		while (angle > kPi) { angle -= 2.0f * kPi; }
		while (angle < -kPi) { angle += 2.0f * kPi; }
		return angle;
	}

	// 1 フレームでどれだけ目標に近づくか(フレームの速さが変わっても同じなめらかさになる式)
	float SmoothFactor(float rate, float deltaTime)
	{
		return 1.0f - std::exp(-rate * deltaTime);
	}

	// ---- タイトル画面の演出(場所は玄関。画面に出すのは吊りランタンとタイトルの文字だけ) ----
	// 吊りランタン: プレイヤーのスタート位置の少し前の頭上に、天井(4.5m)からコードで吊るす。
	// kBulbCenter は揺れの計算で使う重りの位置(ランタンの胴のあたり)。kLanternTop はランタンのいちばん上(鎖の先)
	const DirectX::SimpleMath::Vector3 kBulbCenter(-7.6f, 3.3f, -6.6f);
	constexpr float kBulbHalfSize = 0.07f; // モデルが読み込めなかったときの代わりの箱の大きさ
	constexpr float kCeilingHeight = 4.5f;
	constexpr float kLanternTop = 3.72f;
	constexpr float kLanternHeight = 1.0f; // 鎖を含めた高さ(実物の約 2.6 倍。カメラから小さく見えすぎないように)
	constexpr float kLanternGlassAlpha = 0.3f;
	const DirectX::SimpleMath::Vector3 kBulbColor(1.0f, 0.70f, 0.40f); // 油の炎の橙色
	constexpr float kBulbIntensity = 2.4f;
	constexpr float kBulbRange = 14.0f;
	// ランタンの光は 2 つに分けて出す。
	//   スポットライト(懐中電灯と同じ仕組み): 炎の位置から、カメラの向こうの奥の壁へ向けて出す。
	//     ランタンの枠が影(シャドウマップ)を落とし、光の筋も出る。主な光
	//   全方向の点の光(影なし、近くだけ): ランタンの中や天井をうっすら照らす
	constexpr float kBulbSpotShare = 1.0f;
	constexpr float kLanternGlowShare = 0.25f;
	constexpr float kLanternGlowRange = 3.0f;
	constexpr float kBulbConeInnerDeg = 35.0f;
	constexpr float kBulbConeOuterDeg = 70.0f;
	const DirectX::SimpleMath::Vector3 kLanternAim(0.0f, -0.45f, 1.0f); // 揺れていないときの光の向き(奥の壁の下の方)
	const DirectX::SimpleMath::Vector3 kFlameColor(1.0f, 0.62f, 0.30f); // 炎そのものの明るさ(加算する色)
	// タイトル画面の影の画像は、光のすぐ近く(ランタンの枠)から写す。懐中電灯のときの手前の限界(0.1m)だと、
	// 炎のすぐ横にある枠が写らず、壁に枠の影が出ない
	constexpr float kBulbShadowNear = 0.03f;
	// タイトル画面の光の筋の明るさ(懐中電灯のときの何倍か)。濃いと霧で壁の影が埋もれる
	constexpr float kBulbHazeScale = 0.25f;
	// ランタンの揺れ(ばねで吊るした重り。値は 1kg あたり)
	const DirectX::SimpleMath::Vector3 kBulbPivot(kBulbCenter.x, kCeilingHeight, kBulbCenter.z); // コードの付け根
	constexpr float kGravity = 9.8f;
	constexpr float kCordStiffness = 400.0f; // コードのばねの強さ。重さで約 2.5cm 伸びる
	constexpr float kCordDamping = 3.0f;     // コードの伸び縮みを止める力(上下に何回も弾まないように)
	constexpr float kAirDamping = 0.12f;     // 空気の抵抗(小さいので、振り子の揺れは長く続く)
	// カメラ: 低い所から電球を見上げる。電球は画面の上の方に来て、その下にタイトルの文字が入る
	const DirectX::SimpleMath::Vector3 kTitleEye(-7.1f, 1.3f, -9.9f);
	const DirectX::SimpleMath::Vector3 kTitleTarget(-7.6f, 2.55f, -6.6f);
	// 決定を押した後の流れ(秒): 0 で電球が割れる → 真っ暗 → kTitleLightOnAt で懐中電灯が点いて遊び始める。
	// カメラは真っ暗な間に肩越しへ切り替えておくので、切り替わりは見えない
	constexpr float kTitleBreakFlash = 0.07f;
	constexpr float kTitleLightOnAt = 1.3f;
}

// コンストラクタ
Game::Game()
{
	// シーンの構成はGameの初期化時ではなく、オブジェクト生成時に決める
	// GPUリソースの生成はScene::Init()で行うため、ここでは生成だけに留める

	// 9 部屋の館(壁・床・家具・鍵・ドア)と、敵のウェイポイントの地点を作る
	m_Stage.Build(m_Scene, &m_Lighting, m_Collision, m_Waypoints);

	// プレイヤーは玄関からスタート
	m_Player = m_Scene.AddObject<Player>(&m_Collision, m_Stage.GetPlayerSpawn());

	// プレイヤーの 3D モデル(Mixamo、骨で動くスキンメッシュ)。ファイルがないときは読み込みに失敗し、
	// 代わりに下の仮の体(カプセル)を表示する。位置やアニメーションは UpdatePlayerModel で毎フレーム合わせる。
	m_PlayerModel = m_Scene.AddObject<SkinnedModel>(kPlayerModelPath, &m_Lighting);

	// 手に持つ小物(拳銃・懐中電灯)。位置は UpdatePlayerModel で手の骨に合わせる
	m_GunProp = m_Scene.AddObject<StaticModel>(kGunModelPath, &m_Lighting);
	m_GunProp->SetNodeFilter("empty_mag"); // 銃本体と差し込まれたマガジンだけ(展示用のマガジンは使わない)
	m_GunProp->SetMaterialFilter("p220_mag", false); // マガジンはリロードで動かすので、別に描く
	m_GunProp->SetTextureOverride("p220", std::string(kGunTextureFolder) + "minebea_p9_BaseColor.png");
	// マガジン(手・銃の中)と、リロードで落としたマガジン。どちらも同じモデルのマガジンの部品だけを使う
	for (StaticModel** magazine : { &m_MagazineProp, &m_DroppedMagazineProp })
	{
		*magazine = m_Scene.AddObject<StaticModel>(kGunModelPath, &m_Lighting);
		(*magazine)->SetNodeFilter("empty_mag");
		(*magazine)->SetMaterialFilter("p220_mag", true);
		(*magazine)->SetTextureOverride("p220_mag", std::string(kGunTextureFolder) + "minebea_p9_mag_BaseColor.png");
		(*magazine)->SetVisible(false);
	}
	m_FlashlightProp = m_Scene.AddObject<FlashlightProp>(&m_Lighting);
	m_HolsterProp = m_Scene.AddObject<HolsterProp>(&m_Lighting);

	// タイトル画面の吊りランタンと、天井から吊るすコード(当たり判定はなし。遊んでいる間も火の消えたまま下がっている)。
	// ランタンの大きさと位置はモデルを読み込んでから決める(Init の SetupLantern)
	{
		using DirectX::SimpleMath::Vector3;
		AABB cord;
		cord.min = Vector3(kBulbCenter.x - 0.008f, kLanternTop, kBulbCenter.z - 0.008f);
		cord.max = Vector3(kBulbCenter.x + 0.008f, kCeilingHeight, kBulbCenter.z + 0.008f);
		m_BulbCord = m_Scene.AddObject<BoxObject>(cord,
			DirectX::SimpleMath::Color(0.08f, 0.07f, 0.06f, 1.0f), &m_Lighting, nullptr);

		// ランタン(Poly Haven の Brass Diya Lantern)。真鍮の枠・ガラス・油皿の炎の 3 つのマテリアルでできている。
		// テクスチャは 3 つとも同じ画像で、モデルに書かれた場所(モデルと同じフォルダ)ではなく textures フォルダにある
		m_LanternProp = m_Scene.AddObject<StaticModel>(kLanternModelPath, &m_Lighting);
		for (const char* material : { "brass_diya_lantern", "brass_diya_lantern_glass", "brass_diya_lantern_flame" })
		{
			m_LanternProp->SetTextureOverride(material, kLanternTexturePath);
		}
		// ガラスは半透明にして影も落とさない(光を通す)。炎は自分で光る
		m_LanternProp->SetMaterialStyle("brass_diya_lantern_glass", StaticModel::MaterialStyle::Glass, kLanternGlassAlpha);
		m_LanternProp->SetMaterialStyle("brass_diya_lantern_flame", StaticModel::MaterialStyle::Emissive);

		// モデルが読み込めなかったときの代わり: 小さな光る箱(Init で、読み込めたら隠す)
		AABB bulb;
		bulb.min = kBulbCenter - Vector3(kBulbHalfSize, kBulbHalfSize, kBulbHalfSize);
		bulb.max = kBulbCenter + Vector3(kBulbHalfSize, kBulbHalfSize, kBulbHalfSize);
		m_BulbBox = m_Scene.AddObject<BoxObject>(bulb,
			DirectX::SimpleMath::Color(2.8f, 2.6f, 2.3f, 1.0f), &m_Lighting, nullptr);
	}

	// ステージに置いた明かり(廊下・倉庫・食堂・礼拝堂のランタンと、出口ホールのシャンデリア)。大きさと位置は Init の Setup で決める
	m_StageLights.Build(m_Scene, &m_Lighting);

	// 敵はステージが決めた数だけ作り、それぞれのスタート位置から自分の巡回ルートを回る。
	// プレイヤーより後に追加するので、Update ではプレイヤーが動いた後の位置を見る。
	for (const Stage::EnemySpawn& spawn : m_Stage.GetEnemySpawns())
	{
		Enemy* enemy = m_Scene.AddObject<Enemy>(&m_Collision, &m_Waypoints, spawn.position);
		// 敵はプレイヤーを見張り、明るさの計算にシーンのライトを使う
		enemy->SetTargets(m_Player, &m_Lighting);
		enemy->SetPatrolRoute(spawn.patrolRoute);
		m_Enemies.push_back(enemy);
	}

	// プレイヤーと敵の見た目(仮の体)。位置・向き・身長は毎フレームここから受け取る。
	m_Scene.AddObject<CharacterBody>(
		[this]()
		{
			CharacterBody::Pose pose;
			pose.feet = m_Player->GetTransform().position;
			pose.yaw = m_Player->GetTransform().rotation.y;
			pose.height = m_Player->GetCurrentHeight();
			pose.radius = m_Player->GetSettings().radius;
			// 3D モデルを読み込めたときは仮の体を出さない。
			// 三人称カメラが壁よけで体のすぐ近くまで寄ったときも、画面がふさがるので描かない。
			pose.visible = !(m_PlayerModel != nullptr && m_PlayerModel->IsLoaded()) &&
				!IsPlayerHidden();
			return pose;
		},
		&m_Lighting,
		DirectX::SimpleMath::Color(0.55f, 0.60f, 0.70f, 1.0f),  // 体: 青みがかった灰色
		DirectX::SimpleMath::Color(1.6f, 1.6f, 1.5f, 1.0f),     // 顔の帯: 白
		CharacterBody::FaceStyle::Visor);
	for (Enemy* enemy : m_Enemies)
	{
		m_Scene.AddObject<CharacterBody>(
			[enemy]()
			{
				CharacterBody::Pose pose;
				pose.feet = enemy->GetTransform().position;
				pose.yaw = enemy->GetTransform().rotation.y;
				pose.height = enemy->GetSettings().height;
				pose.radius = enemy->GetSettings().radius;
				pose.tilt = enemy->GetBodyTilt(); // 撃たれてのけぞる・倒れる
				return pose;
			},
			&m_Lighting,
			DirectX::SimpleMath::Color(0.32f, 0.28f, 0.28f, 1.0f),  // 体: 暗い色(懐中電灯で照らさないと見えにくい)
			DirectX::SimpleMath::Color(6.0f, 0.5f, 0.3f, 1.0f),     // 目: 赤。暗闇でも光って見える
			CharacterBody::FaceStyle::Eyes);
	}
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
	// 効果音。音の出る機器がなくてもゲームは遊べるので、失敗しても続ける
	m_Sound.Init(kSoundFolder);
	// 懐中電灯の光の筋。作れなくてもゲームは遊べるので、失敗しても続ける
	if (!m_VolumetricLight.Init())
	{
		OutputDebugStringA("VolumetricLight initialization failed\n");
	}
	if (!m_DustMotes.Init())
	{
		OutputDebugStringA("DustMotes initialization failed\n");
	}

	// ImGui初期化。Win32は入力、DX12は描画を担当する。
	// フォントの画像は Renderer のテクスチャ用ディスクリプタヒープの 0 番に置いてもらう
	IMGUI_CHECKVERSION();
	ImGui::CreateContext();
	ImGui::StyleColorsDark();
	// ゲーム画面とデバッグ画面を日本語で表示するため、Windows の日本語フォントを読み込む
	GameDebugUI::LoadJapaneseFont(16.0f);
	// タイトル画面の題名は大きく出すので、その字だけを大きなフォントで読み込んでおく
	m_HUD.SetTitleFont(GameDebugUI::LoadDisplayFont(GameHUD::kTitleName, 256.0f));
	const bool imguiWin32Initialized = ImGui_ImplWin32_Init(Application::GetWindow());
	const bool imguiDx12Initialized = ImGui_ImplDX12_Init(
		Renderer::GetDevice(),
		Renderer::kFrameCount,
		Renderer::kBackBufferFormat,
		Renderer::GetSrvHeap(),
		Renderer::GetImGuiFontCpuHandle(),
		Renderer::GetImGuiFontGpuHandle());
	m_ImGuiInitialized = imguiWin32Initialized && imguiDx12Initialized;

	// カメラ初期化
	m_Camera.Init();

	// シーン内のオブジェクトを初期化
	m_Scene.Init();

	// プレイヤーのアニメーションを読み込む(モデルの骨の名前と対応させるので、モデルの読み込みの後)
	if (m_PlayerModel != nullptr && m_PlayerModel->IsLoaded())
	{
		m_PlayerAnimator.Load(*m_PlayerModel, kPlayerAnimationFolder);
		if (m_Player != nullptr)
		{
			// その場の旋回・クイックターンで、体の向きを旋回のアニメーションどおりに回すため
			m_PlayerAnimator.ProvideTurnCurves(*m_PlayerModel, *m_Player);
		}
	}
	SetupGunProp();
	SetupLantern();
	m_StageLights.Setup();

	// デバッグ描画初期化
	m_DebugDraw.Init();

	// 鍵・ドア・プレイヤー・敵を最初の状態にして、タイトル画面から始める
	EnterTitle();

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

	// F1 でデバッグ画面の表示を切り替える
	if (Input::GetKeyTrigger(VK_F1))
	{
		m_ShowDebug = !m_ShowDebug;
	}
	// Tab でマウスカーソルを出す / 戻す(デバッグ画面の ImGui をマウスで触りたいとき)。
	// デバッグ画面を閉じているときは、いつもカーソルを固定して視点操作に使う。
	if (Input::GetKeyTrigger(VK_TAB))
	{
		m_CursorFree = !m_CursorFree;
	}
	if (!m_ShowDebug)
	{
		m_CursorFree = false;
	}

	// 決定の入力(タイトル・ゲームオーバー・クリア画面で使う)
	const bool confirm = Input::GetKeyTrigger(VK_RETURN) ||
		Input::GetKeyTrigger(VK_SPACE) ||
		Input::GetButtonTrigger(XINPUT_A) ||
		Input::GetButtonTrigger(XINPUT_START);

	// ゲームの流れ: タイトル -> 遊ぶ -> (捕まる -> やり直し) -> 脱出 -> タイトル
	switch (m_State)
	{
	case State::Title:
		UpdateTitle(confirm);
		break;

	case State::Playing:
		UpdatePlaying();
		break;

	case State::GameOver:
		if (confirm || Input::GetKeyTrigger(VK_R))
		{
			StartGame();
			m_State = State::Playing;
		}
		break;

	case State::Clear:
		if (confirm)
		{
			EnterTitle();
		}
		break;
	}

	m_HUD.Update(kDeltaTime);

	// カメラとライトを、このフレームのプレイヤーの位置に合わせる
	// (手に持った懐中電灯から光を出すので、プレイヤーのモデルを先に動かしてからライトを決める)
	UpdateCamera();
	if (m_State == State::Title)
	{
		ApplyTitleCamera(); // タイトルの間は、肩越しのカメラの代わりに演出のカメラ
	}
	UpdatePlayerModel();
	// 撃つのは、カメラと手(銃口)の位置がこのフレームのものになってから。銃口の光はライトで使う
	UpdateGun();
	UpdateFootsteps();
	UpdateBulbSwing();
	UpdateLighting();
}

// 最初から遊び始める(やり直しも同じ)
void Game::StartGame()
{
	// ドアを閉めて鍵を元の場所に戻し、敵の通れる道もドアが閉じた状態で作り直す
	m_Stage.Reset(m_Collision);
	RebuildWaypoints();

	if (m_Player != nullptr)
	{
		m_Player->Respawn();
	}
	if (m_PlayerModel != nullptr && m_PlayerModel->IsLoaded() && m_Player != nullptr)
	{
		m_PlayerAnimator.Reset(*m_PlayerModel, *m_Player);
	}
	if (m_Player != nullptr)
	{
		m_LastTurnSerial = m_Player->GetTurn().serial;
	}
	m_HoldTurnBasis = false;
	for (Enemy* enemy : m_Enemies)
	{
		enemy->Respawn();
	}

	m_Gun.Reset();
	m_LastShotAge = 999.0f;
	m_ReloadSoundStage = 2;
	m_DroppedMagazineActive = false;
	if (m_DroppedMagazineProp != nullptr) { m_DroppedMagazineProp->SetVisible(false); }
	m_StepDistance = 0.0f;
	if (m_Player != nullptr)
	{
		m_LastEquipment = m_Player->IsGunInHand() ? 1 : 0;
		m_LastFlashlightOn = m_Player->IsFlashlightOn();
	}
	m_Keys = 0;
	m_PlayTime = 0.0f;
	m_Action = Stage::Action();
	m_HUD.ClearMessage();
	m_CameraDirector.Reset();
	m_RoomShot = -1;
	if (m_Player != nullptr)
	{
		// 三人称カメラをプレイヤーの真後ろに置き直す
		m_ThirdPerson.Reset(m_Player->GetEyePosition(), m_Player->GetTransform().rotation.y);
	}
}

// タイトル画面にする。ステージ・プレイヤー・敵を最初の状態にしてから、演出の場面を作る
void Game::EnterTitle()
{
	StartGame();
	m_State = State::Title;

	// 演出を最初から(乱数だけは続きを使い、毎回少し違う明滅にする)
	const unsigned int seed = m_Title.seed;
	m_Title = TitleScene();
	m_Title.seed = seed;
	m_Title.bulbTimer = 2.2f; // 最初の暗転までは少し長めに見せる
	// 電球は最初から少し揺れている(静かな絵で始めない)
	m_BulbOffset = DirectX::SimpleMath::Vector3(0.0f, 0.0f, 0.0f);
	m_BulbVelocity = DirectX::SimpleMath::Vector3(0.0f, 0.0f, 0.0f);
	KickBulb(0.45f);
	if (m_Player != nullptr)
	{
		// 懐中電灯はまだ点けない(決定を押した後の暗闇で点ける)
		m_Player->SetFlashlightOn(false);
		m_LastFlashlightOn = false;
	}
}

// タイトル画面の 1 フレーム
void Game::UpdateTitle(bool confirm)
{
	m_Title.time += kDeltaTime;
	if (m_Title.introTime < 0.0f)
	{
		// 決定を押したら電球が割れる(一瞬だけ強く光ってから消える)
		if (confirm)
		{
			m_Title.introTime = 0.0f;
			m_Sound.Play(SoundEffects::Id::LanternBreak, 0.9f);
			KickBulb(1.2f); // 割れた勢いで大きく揺れる(真っ暗なので見えるのは割れた瞬間の光だけ)
		}
	}
	else
	{
		m_Title.introTime += kDeltaTime;
		// 真っ暗な中で懐中電灯を点けて、そのまま遊び始める(ここで初めて主人公が見える)
		if (m_Title.introTime >= kTitleLightOnAt)
		{
			if (m_Player != nullptr)
			{
				m_Player->SetFlashlightOn(true);
				m_LastFlashlightOn = true;
			}
			m_Sound.Play(SoundEffects::Id::FlashlightClick, 0.8f);
			m_State = State::Playing;
			m_PlayTime = 0.0f;
			m_Title.bulbLevel = 0.0f;
			return;
		}
	}
	UpdateTitleBulb();
}

// 電球の明滅。
//   点いている間: ときどき一瞬だけ暗くなる。点くときは何回かチカチカしてから落ち着く
//   消えている間: 短い瞬き、またはときどき長い暗転
void Game::UpdateTitleBulb()
{
	TitleScene& title = m_Title;

	// 決定を押した後: 割れた瞬間だけ強く光り、あとは消えたまま
	if (title.introTime >= 0.0f)
	{
		title.bulbLevel = title.introTime < kTitleBreakFlash ? 2.5f : 0.0f;
		return;
	}

	title.bulbTimer -= kDeltaTime;
	if (title.bulbOn)
	{
		if (title.stutter > 0)
		{
			// 点く途中のチカチカ: 点く・消えるを短い間隔で繰り返す
			title.stutterTimer -= kDeltaTime;
			if (title.stutterTimer <= 0.0f)
			{
				--title.stutter;
				title.stutterTimer = 0.04f + 0.07f * TitleRandom();
			}
			title.bulbLevel = (title.stutter % 2 == 1) ? 0.0f : 0.75f;
		}
		else if (title.dip > 0.0f)
		{
			title.dip -= kDeltaTime;
			title.bulbLevel = 0.3f;
		}
		else
		{
			// フィラメントのかすかな揺れ。1 秒に 0.7 回くらい、一瞬だけ暗くなる
			title.bulbLevel = 0.9f + 0.1f * TitleRandom();
			if (TitleRandom() < 0.7f * kDeltaTime)
			{
				title.dip = 0.03f + 0.06f * TitleRandom();
			}
		}

		if (title.bulbTimer <= 0.0f && title.stutter == 0)
		{
			// 消える。短い瞬きか、長い暗転
			title.bulbOn = false;
			title.longDark = TitleRandom() < 0.5f;
			title.bulbTimer = title.longDark ? 0.9f + 0.8f * TitleRandom() : 0.08f + 0.18f * TitleRandom();
			if (title.longDark)
			{
				// 長い暗転の始まり: 火が苦しそうにはためいて、フッと消える
				m_Sound.PlayVaried(SoundEffects::Id::LanternGutter, 0.4f, 0.05f);
			}
		}
	}
	else
	{
		title.bulbLevel = 0.0f;
		if (title.bulbTimer <= 0.0f)
		{
			// 点く。長い暗転の後はチカチカしてから火が戻り、ボッと燃え上がる(短い瞬きの後は小さく)
			title.bulbOn = true;
			title.bulbTimer = 1.6f + 2.6f * TitleRandom();
			title.stutter = title.longDark ? 2 + 2 * static_cast<int>(TitleRandom() * 2.0f) : 0;
			title.stutterTimer = 0.05f;
			title.dip = 0.0f;
			m_Sound.PlayVaried(SoundEffects::Id::LanternFlare, title.longDark ? 0.5f : 0.2f, 0.05f);
			if (title.longDark)
			{
				// 長い暗転の間に、暗闇で何かがランタンに触れていった(点いたとき大きく揺れている)
				KickBulb(0.6f + 0.4f * TitleRandom());
			}
		}
	}
}

// タイトルのカメラ。電球が割れて真っ暗になったら、肩越しのカメラ(UpdateCamera で m_Camera に入れた位置)のままにする
void Game::ApplyTitleCamera()
{
	if (!UsesThirdPerson())
	{
		return; // デバッグ用のカメラを使っている間は、そちらを優先
	}
	if (m_Title.introTime >= kTitleBreakFlash + 0.3f)
	{
		return; // 真っ暗な間に切り替えておく
	}
	using DirectX::SimpleMath::Vector3;
	// 手で持ったカメラのように、ほんの少しだけ揺らす
	const float t = m_Title.time;
	const Vector3 eye = kTitleEye + Vector3(std::sin(t * 0.53f) * 0.04f, std::sin(t * 0.71f) * 0.025f, 0.0f);
	m_Camera.SetPose(eye, kTitleTarget);
}

// タイトル画面の間は主人公を描かない(電球と文字だけを見せる)。カメラが体のすぐ近くにあるときも描かない
bool Game::IsPlayerHidden() const
{
	return m_State == State::Title || IsCameraInsidePlayer();
}

// 0 から 1 の乱数(xorshift。明滅のばらつきに使うだけなので簡単なもの)
float Game::TitleRandom()
{
	unsigned int& x = m_Title.seed;
	x ^= x << 13;
	x ^= x >> 17;
	x ^= x << 5;
	return static_cast<float>(x & 0xFFFFFFu) / static_cast<float>(0x1000000);
}

// 電球の揺れを 1 フレーム進める。
// 電球を「天井からばねで吊るした 1kg の重り」として、重力・ばねの力・抵抗から速さと位置を求める。
// 横へ押すと重力で戻されて振り子になり、コードが少し伸び縮みするので上下にも弾む。
void Game::UpdateBulbSwing()
{
	using DirectX::SimpleMath::Matrix;
	using DirectX::SimpleMath::Quaternion;
	using DirectX::SimpleMath::Vector3;

	// 止まっているときのコードの長さ(付け根から電球の中心まで)と、引っぱられていないときの長さ
	// (電球の重さでちょうど kBulbCenter まで伸びるように、伸びる分を引いておく)
	const float hangLength = kCeilingHeight - kBulbCenter.y;
	const float restLength = hangLength - kGravity / kCordStiffness;

	// ばねは硬いので、1 フレームを 4 つに分けて進める(一度に大きく進めると計算が暴れる)
	constexpr int kSubSteps = 4;
	const float dt = kDeltaTime / kSubSteps;
	for (int i = 0; i < kSubSteps; ++i)
	{
		const Vector3 fromPivot = kBulbCenter + m_BulbOffset - kBulbPivot;
		const float length = (std::max)(fromPivot.Length(), 0.001f);
		const Vector3 along = fromPivot / length; // 付け根から電球への向き

		Vector3 acceleration(0.0f, -kGravity, 0.0f);
		acceleration -= along * (kCordStiffness * (length - restLength)); // ばね: 伸びた分だけ引き戻す
		acceleration -= along * (kCordDamping * m_BulbVelocity.Dot(along)); // コードの向きの動きは早く止める
		acceleration -= m_BulbVelocity * kAirDamping;                       // 空気の抵抗
		if (m_State == State::Title)
		{
			// すきま風: ゆっくり向きの変わる弱い風で、揺れが完全には止まらない
			const float t = m_Title.time;
			acceleration += Vector3(std::sin(t * 0.37f) * 0.12f, 0.0f, std::cos(t * 0.23f) * 0.10f);
		}

		// 速さを先に更新してから位置を進める(半陰的オイラー法。ばねでもエネルギーが増えていかない)
		m_BulbVelocity += acceleration * dt;
		m_BulbOffset += m_BulbVelocity * dt;
	}

	// 電球とコードの箱を動かす。どちらも「真下に下がった形」で作ってあるので、
	// 真下 → 今のコードの向き の回転をかける(コードは伸びた分だけ縦に伸ばす)
	const Vector3 bulbPosition = kBulbCenter + m_BulbOffset;
	const Vector3 fromPivot = bulbPosition - kBulbPivot;
	const float length = (std::max)(fromPivot.Length(), 0.001f);
	const Vector3 along = fromPivot / length;
	const Vector3 down(0.0f, -1.0f, 0.0f);
	Quaternion rotation = Quaternion::Identity;
	Vector3 axis = down.Cross(along);
	const float sinAngle = axis.Length();
	if (sinAngle > 1e-5f)
	{
		axis /= sinAngle;
		rotation = Quaternion::CreateFromAxisAngle(axis, std::atan2(sinAngle, down.Dot(along)));
	}
	const Matrix rotationMatrix = Matrix::CreateFromQuaternion(rotation);
	// 止まっている形 → 今の形 の行列(重りのまわりに回してから、重りの今の位置へ動かす)
	m_BulbWorld = Matrix::CreateTranslation(-kBulbCenter) * rotationMatrix * Matrix::CreateTranslation(bulbPosition);
	if (m_BulbBox != nullptr)
	{
		m_BulbBox->SetWorldMatrix(m_BulbWorld);
	}
	if (m_LanternProp != nullptr)
	{
		m_LanternProp->SetWorldMatrixOverride(m_LanternRest * m_BulbWorld);
	}
	if (m_BulbCord != nullptr)
	{
		// コードはランタンのいちばん上から天井まで。ばねが伸びた分だけ縦に伸ばす
		const float hangOffset = kLanternTop - kBulbCenter.y;
		const float stretch = (length - hangOffset) / (hangLength - hangOffset);
		m_BulbCord->SetWorldMatrix(Matrix::CreateTranslation(-kBulbPivot) *
			Matrix::CreateScale(1.0f, stretch, 1.0f) * rotationMatrix * Matrix::CreateTranslation(kBulbPivot));
	}
}

// ランタンを横へ押す。向きは乱数で決め、速さを今の揺れに足す
void Game::KickBulb(float speed)
{
	const float angle = TitleRandom() * 2.0f * kPi;
	m_BulbVelocity += DirectX::SimpleMath::Vector3(std::cos(angle), 0.0f, std::sin(angle)) * speed;
}

// ランタンの光の出る位置(炎)と向き(揺れに合わせて傾ける)
void Game::GetBulbLight(DirectX::SimpleMath::Vector3& position, DirectX::SimpleMath::Vector3& direction) const
{
	using DirectX::SimpleMath::Vector3;
	position = Vector3::Transform(m_FlameRest, m_BulbWorld);
	Vector3 aim = kLanternAim;
	aim.Normalize();
	direction = Vector3::TransformNormal(aim, m_BulbWorld);
	direction.Normalize();
}

// ランタンのモデルを、天井から下がった位置と大きさに合わせる(モデルを読み込んだ後に 1 回)。
// 鎖の先(モデルのいちばん上の真ん中)が kLanternTop に来るように置き、高さを kLanternHeight にそろえる
void Game::SetupLantern()
{
	using DirectX::SimpleMath::Matrix;
	using DirectX::SimpleMath::Vector3;
	m_FlameRest = kBulbCenter;
	Vector3 low;
	Vector3 high;
	const bool loaded = m_LanternProp != nullptr && m_LanternProp->IsLoaded() &&
		m_LanternProp->GetLocalBounds(low, high) && high.y > low.y;
	if (m_BulbBox != nullptr)
	{
		m_BulbBox->SetVisible(!loaded); // 読み込めなかったときだけ、代わりの箱を出す
	}
	if (!loaded)
	{
		return;
	}
	const float scale = kLanternHeight / (high.y - low.y);
	const Vector3 hook((low.x + high.x) * 0.5f, high.y, (low.z + high.z) * 0.5f);
	m_LanternRest = Matrix::CreateTranslation(-hook) * Matrix::CreateScale(scale) *
		Matrix::CreateTranslation(kBulbCenter.x, kLanternTop, kBulbCenter.z);

	// 光は炎の真ん中から出す(炎の部品が見つからなければ、ランタンの胴のあたりから)
	Vector3 flameLow;
	Vector3 flameHigh;
	if (m_LanternProp->GetMaterialLocalBounds("brass_diya_lantern_flame", flameLow, flameHigh))
	{
		m_FlameRest = Vector3::Transform((flameLow + flameHigh) * 0.5f, m_LanternRest);
	}
	std::printf("Lantern: scale=%.4f flame=(%.2f, %.2f, %.2f)\n", scale, m_FlameRest.x, m_FlameRest.y, m_FlameRest.z);
}

// 今、三人称カメラを使っているか(デバッグ画面で固定カメラや手動カメラにしていなければ true)
bool Game::UsesThirdPerson() const
{
	const auto& view = m_DebugUI.GetPlayerViewSettings();
	const bool debugCamera = m_ShowDebug &&
		(m_DebugUI.GetCameraSettings().editPose || view.followCamera);
	return !debugCamera && !view.fixedCameras;
}

// 遊んでいる間の 1 フレーム
void Game::UpdatePlaying()
{
	if (m_Player == nullptr || m_Enemies.empty())
	{
		return;
	}

	m_PlayTime += kDeltaTime;

	// プレイヤーの移動の向き(W で進む方向)。
	//   三人称カメラ: カメラが向いている左右の方向
	//   固定カメラ: カメラが切り替わっても、移動の入力を離すまでは前のカメラの向き(入力の引き継ぎ)
	//   デバッグ用カメラ: そのカメラの向き
	// ImGui に文字を入力している間は操作を止める。
	const bool inputEnabled = !(m_ImGuiInitialized && ImGui::GetIO().WantCaptureKeyboard);
	const auto& view = m_DebugUI.GetPlayerViewSettings();
	if (UsesThirdPerson())
	{
		// クイックターンでカメラが回り込んでも、移動の入力を離すまでは振り向く前の向きのまま
		// (そうしないと、押し続けている「後ろ」がカメラと一緒に回り、また振り向いてしまう)
		if (m_HoldTurnBasis && !m_Player->HasMoveInput())
		{
			m_HoldTurnBasis = false;
		}
		m_Player->SetMoveBasis(m_HoldTurnBasis ? m_TurnBasis : m_ThirdPerson.GetMoveForward());
	}
	else if (view.fixedCameras && !(m_ShowDebug && (m_DebugUI.GetCameraSettings().editPose || view.followCamera)))
	{
		m_Player->SetMoveBasis(m_CameraDirector.UpdateMoveBasis(m_Player->HasMoveInput()));
	}
	else
	{
		m_Player->SetMoveBasis(m_Camera.GetForward());
	}
	m_Player->SetInputEnabled(inputEnabled);
	// デバッグ画面でマウスカーソルを出している間は、右クリックで構えない(ImGui を触るため)
	m_Player->SetAimAllowed(!(m_ShowDebug && m_CursorFree));
	m_Player->SetSwapAllowed(!m_Gun.IsReloading()); // リロードの途中は持ち替えない
	m_Player->SetLightSwapAllowed(!m_Gun.IsReloading()); // リロードの途中はペンライトを出し入れしない(終わってから)
	// ペンライトを自動で出す・しまうための「見えやすさ」: 立っている所と、向いている先(1.5m・3m 先。壁があればその手前)の
	// 部屋の明るさのうち、一番暗いもの(自分のライトと銃口の光は入れない)。
	// 明かりの下に立っていても、向いている先が暗ければ見えづらいので、ライトを出す
	{
		const DirectX::SimpleMath::Vector3 eye = m_Player->GetEyePosition();
		const DirectX::SimpleMath::Vector3 facing = m_Player->GetFacing();
		float visibility = m_Lighting.SampleRoomBrightness(eye);
		const float reaches[] = { 1.5f, 3.0f };
		for (const float reach : reaches)
		{
			float distance = reach;
			RaycastHit wall;
			if (m_Collision.Raycast(eye, facing, reach, &wall))
			{
				distance = (std::max)(wall.distance - 0.3f, 0.0f);
			}
			visibility = (std::min)(visibility, m_Lighting.SampleRoomBrightness(eye + facing * distance));
		}
		m_Player->SetRoomBrightness(visibility);
	}

	// デバッグ用のワープ: デバッグ画面を出している間は 1 から 9 のキー、またはステージウィンドウのボタン
	if (m_ShowDebug && inputEnabled)
	{
		for (int i = 0; i < static_cast<int>(m_Stage.GetShots().size()) && i < 9; ++i)
		{
			if (Input::GetKeyTrigger(VK_1 + i))
			{
				m_PendingWarp = i;
			}
		}
		// F2: 敵タブで選んでいる敵を、プレイヤーの 5m 前に呼ぶ(撃つ練習用)。
		// プレイヤーと同じ向き(背中を向けた形)で立たせる。間に壁があれば、壁の手前まで
		if (Input::GetKeyTrigger(VK_F2) && !m_Enemies.empty())
		{
			const int index = (std::clamp)(m_DebugUI.GetSelectedEnemy(), 0, static_cast<int>(m_Enemies.size()) - 1);
			const DirectX::SimpleMath::Vector3 facing = m_Player->GetFacing();
			float distance = 5.0f;
			RaycastHit wall;
			if (m_Collision.Raycast(m_Player->GetEyePosition(), facing, distance + 0.6f, &wall))
			{
				distance = (std::max)(1.0f, wall.distance - 0.6f);
			}
			m_Enemies[index]->PlaceAt(m_Player->GetTransform().position + facing * distance,
				std::atan2(facing.x, facing.z));
		}
	}
	if (m_PendingWarp >= 0)
	{
		WarpToRoom(m_PendingWarp);
		m_PendingWarp = -1;
	}

	// シーン内の全オブジェクトを更新(プレイヤーが動き、敵が見て動く)
	m_Scene.Update();
	UpdateItemSounds();

	// クイックターンや、移動の入力でその場で振り向いたときは、カメラを振り向いた先(プレイヤーの後ろ)へ回り込ませる。
	// (回り込まないと、止まったときに体がカメラの向きへ向き直って、振り向いた向きが元に戻ってしまう)
	const Player::TurnState& turn = m_Player->GetTurn();
	if (turn.serial != m_LastTurnSerial)
	{
		m_LastTurnSerial = turn.serial;
		if ((turn.kind == Player::TurnKind::Quick || turn.fromInput) && UsesThirdPerson())
		{
			if (!m_HoldTurnBasis)
			{
				m_TurnBasis = m_ThirdPerson.GetMoveForward();
				m_HoldTurnBasis = true;
			}
			m_ThirdPerson.SwingTo(turn.startYaw + turn.angle);
		}
	}

	// デバッグ表示用: プレイヤーの目から正面へレイを飛ばし、何に当たるかを調べる
	m_ForwardRayHit = m_Collision.Raycast(
		m_Player->GetEyePosition(),
		m_Player->GetFacing(),
		kForwardRayLength,
		&m_ForwardHit);

	// ---- 調べる(鍵を拾う・扉を開ける) ----
	m_Action = m_Stage.FindAction(m_Player->GetTransform().position, m_Keys);
	const bool interact = inputEnabled &&
		(Input::GetKeyTrigger(VK_E) || Input::GetButtonTrigger(XINPUT_A));
	if (interact)
	{
		switch (m_Action.type)
		{
		case Stage::ActionType::TakeKey:
		{
			const int keyId = m_Stage.GetKeys()[m_Action.index].id;
			m_Stage.Perform(m_Action, m_Collision, m_Keys);
			m_Sound.Play(SoundEffects::Id::KeyPickup, 0.8f);
			m_HUD.ShowMessage(std::string(Stage::GetKeyName(keyId)) + u8"を手に入れた", 3.0f);
			break;
		}
		case Stage::ActionType::OpenDoor:
		{
			const std::string doorName = m_Stage.GetDoors()[m_Action.index].name;
			if (m_Stage.Perform(m_Action, m_Collision, m_Keys))
			{
				m_Sound.Play(SoundEffects::Id::DoorOpen, 0.8f);
				// ドアが開いて通れる場所が増えたので、敵の道を作り直す
				RebuildWaypoints();
			}
			m_HUD.ShowMessage(doorName + u8"を開けた", 3.0f);
			break;
		}
		case Stage::ActionType::Locked:
			m_Sound.Play(SoundEffects::Id::DoorLocked, 0.8f);
			m_HUD.ShowMessage(u8"鍵がかかっている。どこかに鍵があるはずだ", 3.0f);
			break;
		case Stage::ActionType::Escape:
			m_Sound.Play(SoundEffects::Id::DoorOpen, 0.8f);
			m_State = State::Clear;
			return;
		default:
			break;
		}
		// 調べた後の状態で案内を出し直す
		m_Action = m_Stage.FindAction(m_Player->GetTransform().position, m_Keys);
	}

	// ---- どれか 1 体の敵に捕まったらゲームオーバー ----
	for (const Enemy* enemy : m_Enemies)
	{
		if (enemy->IsTouchingPlayer())
		{
			m_State = State::GameOver;
			break;
		}
	}
}

// 描画
void Game::Draw()
{
	// 描画前処理
	Renderer::DrawStart();

	if (m_ImGuiInitialized)
	{
		// ImGuiの1フレームを開始
		ImGui_ImplDX12_NewFrame();
		ImGui_ImplWin32_NewFrame();
		ImGui::NewFrame();

		// ゲーム画面の文字(状態ごとに出すものが違う)
		switch (m_State)
		{
		case State::Title:
		{
			// 決定を押したら、電球が割れるのと同時に文字も消していく
			const float visibility = m_Title.introTime < 0.0f ? 1.0f : (std::max)(0.0f, 1.0f - m_Title.introTime / 0.25f);
			m_HUD.DrawTitle(m_Title.bulbLevel, visibility, m_Title.time);
			break;
		}
		case State::Playing:
		{
			GameHUD::PlayingInfo info;
			info.roomName = (m_RoomShot >= 0) ? m_Stage.GetShots()[m_RoomShot].roomName : "";
			info.objective = m_Stage.GetObjective(m_Keys);
			info.keys = m_Keys;
			info.prompt = m_Action.prompt;
			info.playTime = m_PlayTime;
			info.flashlightOn = m_Player != nullptr && m_Player->IsFlashlightOn();
			info.holdingGun = m_Player != nullptr && m_Player->GetEquipment() == Player::Equipment::Gun;
			info.chased = IsAnyEnemyChasing();
			info.showReticle = UsesThirdPerson(); // 肩越しのカメラのときだけ、画面の真ん中に印を出す
			// 銃: 構えている間は、弾の散らばる範囲を円で出す。
			// 散らばりの角度を画面の大きさ(ピクセル)に直す(カメラの縦の視野角は 60 度)
			info.aiming = m_Player != nullptr && m_Player->IsAiming();
			info.reticleRadius = std::tan(m_Gun.GetSpreadRadians()) / std::tan(kPi / 6.0f) *
				ImGui::GetIO().DisplaySize.y * 0.5f;
			info.hitMarker = m_Gun.GetHitMarkerAmount();
			info.magazine = m_Gun.GetMagazine();
			info.reserve = m_Gun.GetReserve();
			info.reloading = m_Gun.IsReloading();
			info.reloadProgress = m_Gun.GetReloadProgress();
			m_HUD.DrawPlaying(info);
			break;
		}
		case State::GameOver:
			m_HUD.DrawGameOver(m_PlayTime);
			break;
		case State::Clear:
			m_HUD.DrawClear(m_PlayTime);
			break;
		}

		// デバッグ画面(F1 で表示・非表示)。
		// 「デバッグ」ウィンドウ 1 つにまとめ、中身はタブで切り替える(タブの並び = ここで呼ぶ順)
		if (m_ShowDebug)
		{
			m_DebugUI.BeginPanel();

			GameDebugUI::StageInfo stageInfo;
			stageInfo.stateName = GetStateName();
			stageInfo.shotIndex = m_RoomShot;
			stageInfo.basisHeld = m_CameraDirector.IsBasisHeld();
			stageInfo.cutCount = m_CameraDirector.GetCutCount();
			stageInfo.keys = m_Keys;
			const int warp = m_DebugUI.DrawStage(m_Stage, stageInfo, m_ThirdPerson.GetSettings());
			if (m_Player != nullptr)
			{
				m_DebugUI.DrawPlayer(
					*m_Player, m_ForwardRayHit ? &m_ForwardHit : nullptr, m_PlayerAnimator.GetSettings());
			}
			m_DebugUI.DrawHeldItems(m_PlayerAnimator.GetSettings(), m_Gun);
			m_DebugUI.DrawSound(m_Sound, m_PlayerAnimator.GetSettings());
			m_DebugUI.DrawLightEffects(m_VolumetricLight.GetSettings(), m_FlashlightShadow.GetSettings(), m_StageLights.GetSettings(), m_DustMotes.GetSettings());
			m_DebugUI.DrawEnemy(m_Enemies, m_Waypoints);
			m_DebugUI.Draw(); // カメラ・形状

			m_DebugUI.EndPanel();
			if (warp >= 0 && m_State == State::Playing)
			{
				m_PendingWarp = warp; // 次の Update でワープする
			}
		}
	}

	// つやの計算に使うカメラの位置(各オブジェクトは描くたびにライトの値を送るので、描く前に入れる)
	m_Lighting.SetEyePosition(m_Camera.GetPosition());

	// 懐中電灯の影: 先にライトから見たシーンの深度を影の画像に描いておく(部屋を描くときに使う)
	// タイトル画面では同じ仕組みで電球の影を描く(金網の棒まで写すため、手前の限界だけ近づける)
	{
		FlashlightShadow::Settings& shadow = m_FlashlightShadow.GetSettings();
		const float nearPlane = shadow.nearPlane;
		if (m_State == State::Title)
		{
			shadow.nearPlane = kBulbShadowNear;
		}
		m_FlashlightShadow.Render(m_Scene, m_Camera, m_Lighting);
		shadow.nearPlane = nearPlane;
	}

	// シーン内の全オブジェクトを描画
	m_Scene.Draw(&m_Camera);

	// 懐中電灯の光の筋。部屋やキャラクターを描き終えた深度(壁までの距離)を読むので、シーンの後に描く
	// (タイトル画面では電球の光の筋。霧を薄くして、壁に落ちた金網の影を見せる)
	{
		VolumetricLight::Settings& haze = m_VolumetricLight.GetSettings();
		const float intensity = haze.intensity;
		if (m_State == State::Title)
		{
			// 光の筋の明るさは懐中電灯の強さ(初期値 6、前は 2)に合わせて小さくしてあるので、
			// 強さを掛けていない電球の光では、その分を戻す
			haze.intensity *= kBulbHazeScale * m_DebugUI.GetLightingSettings().flashIntensity / kFlashIntensityBefore;
		}
		m_VolumetricLight.Draw(m_Camera, m_Lighting);
		haze.intensity = intensity;
	}
	// 光の中に漂うほこりの粒(光の筋と同じく加算で重ねる)
	m_DustMotes.Draw(m_Camera, m_Lighting);

	// デバッグ描画
	m_DebugDraw.BeginFrame();
	if (m_ShowDebug)
	{
		DrawDebugShapes();
	}
	m_DebugDraw.Draw(&m_Camera);

	if (m_ImGuiInitialized)
	{
		// 3D描画の上にImGuiを重ねて表示
		ImGui::Render();
		ImGui_ImplDX12_RenderDrawData(ImGui::GetDrawData(), Renderer::GetCommandList());
	}

	// 描画後処理
	Renderer::DrawEnd();
}

// 終了処理
void Game::Uninit()
{
	// マウスカーソルの固定をやめて、矢印に戻す
	m_Look.Unlock(Application::GetWindow());

	// GPU がまだ使っているバッファやテクスチャを消さないよう、描き終わるまで待つ
	Renderer::WaitForGpu();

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
		ImGui_ImplDX12_Shutdown();
		ImGui_ImplWin32_Shutdown();
		ImGui::DestroyContext();
		m_ImGuiInitialized = false;
	}

	// 描画終了処理
	Renderer::Uninit();

	// 効果音の終了処理
	m_Sound.Uninit();

	// 入力システム終了処理
	Input::Release();
}

// 三人称カメラが壁よけで、プレイヤーの体のすぐ近くまで寄っているか
bool Game::IsCameraInsidePlayer() const
{
	return UsesThirdPerson() && m_ThirdPerson.GetCurrentDistance() < 0.6f;
}

// プレイヤーの 3D モデルのアニメーションを進め、位置・向き・大きさをプレイヤーに合わせる
void Game::UpdatePlayerModel()
{
	if (m_PlayerModel == nullptr || m_Player == nullptr || !m_PlayerModel->IsLoaded())
	{
		// モデルがないとき(仮の体で表示しているとき)は、手に持つ小物も出さない
		if (m_FlashlightProp != nullptr) { m_FlashlightProp->SetVisible(false); }
		if (m_HolsterProp != nullptr) { m_HolsterProp->SetVisible(false); }
		if (m_GunProp != nullptr) { m_GunProp->SetVisible(false); }
		if (m_MagazineProp != nullptr) { m_MagazineProp->SetVisible(false); }
		return;
	}

	const bool caught = m_State == State::GameOver;

	// ---- ライトをカメラの見ている所へ向ける ----
	// 1. カメラの正面にレイを飛ばし、当たった点(壁・床)を「照らしたい点」にする。
	//    カメラは肩の後ろにあって手とは位置がずれているので、向きではなく「点」を渡すと、
	//    画面の真ん中に見えている所を、手のライトがちゃんと照らす。
	// 2. 止まっているときに、カメラが体の正面から横を向いたら、体ごとそちらへ向き直る。
	//    向き直る速さは腕より遅くしてあるので、ライトと腕が先に動き、体が少し遅れてついてくる
	//    (腕だけで向けると不自然で、真横や後ろも照らせないため)。
	const PlayerAnimator::Settings& armSettings = m_PlayerAnimator.GetSettings();
	const bool holdingLight = m_Player->GetEquipment() == Player::Equipment::Unarmed || armSettings.gunOneHandedWithLight;
	// (銃をしまっている間と、銃を片手で持っている間は、左手のペンライトをカメラの方へ向ける)
	// 銃を構えている間も、同じ「画面の真ん中に見えている点」を狙う点として渡す(銃口をそこへ向ける)
	const bool aimingGun = m_Player->IsAiming();
	if (((armSettings.lightFollowsCamera && holdingLight) || aimingGun) && !caught)
	{
		const DirectX::SimpleMath::Vector3 eye = m_Camera.GetPosition();
		const DirectX::SimpleMath::Vector3 forward = m_Camera.GetForward();
		RaycastHit aimHit;
		const DirectX::SimpleMath::Vector3 aimPoint = m_Collision.Raycast(eye, forward, kAimDistance, &aimHit)
			? aimHit.point
			: eye + forward * kAimDistance;
		m_PlayerAnimator.SetAimTarget(aimPoint);

		// 移動の入力があるとき(歩き出す前に向き直っているときも)と、その場の旋回の途中は、
		// 体の向きをプレイヤーに任せる
		if (holdingLight && m_State == State::Playing && m_Player->GetHorizontalSpeed() < 0.3f &&
			!m_Player->HasMoveInput() && !m_Player->IsTurning())
		{
			float& yaw = m_Player->GetTransform().rotation.y;
			const float cameraYaw = std::atan2(forward.x, forward.z);
			const float difference = WrapAngle(cameraYaw - yaw);
			const float limit = armSettings.bodyTurnStartDeg * (kPi / 180.0f);
			const float stepLimit = m_Player->GetSettings().turnInPlaceMinDeg * (kPi / 180.0f);
			if (std::fabs(difference) >= stepLimit && m_Player->RequestTurnInPlace(difference))
			{
				// カメラを大きく振ったときは、足を踏み替えてカメラの方へ向き直る
				// (体の向きは、旋回のアニメーションに合わせてプレイヤーが回す)
			}
			else if (std::fabs(difference) > limit)
			{
				// はみ出した分だけ、なめらかに向き直る(ちょうど限界の角度で止まる)
				const float excess = difference - std::copysign(limit, difference);
				yaw = WrapAngle(yaw + excess * SmoothFactor(armSettings.bodyTurnRate, kDeltaTime));
			}
		}
	}
	else
	{
		m_PlayerAnimator.ClearAimTarget();
	}

	// Mixamo のモデルはセンチメートル単位なので 0.01 倍してメートルに直す。
	// モデルの正面の向きのずれ(Mixamo は -Z を向いている)は PlayerAnimator が求めている。
	Transform& transform = m_PlayerModel->GetTransform();
	transform.position = m_Player->GetTransform().position;
	transform.rotation = DirectX::SimpleMath::Vector3(
		0.0f, m_Player->GetTransform().rotation.y + m_PlayerAnimator.GetModelYawOffset(), 0.0f);
	const float scale = PlayerAnimator::kModelScale;
	transform.scale = DirectX::SimpleMath::Vector3(scale, scale, scale);

	// 1. 動きの状態から体全体のアニメーションを選び(捕まったら倒れる)、時間を進めて骨を動かす
	// 2. 持っているものに合わせて、右腕を IK で動かす
	m_PlayerAnimator.SetReload(m_Gun.IsReloading(), m_Gun.GetReloadProgress(), m_ReloadFromEmpty);
	m_PlayerAnimator.Update(*m_PlayerModel, *m_Player, caught);
	m_PlayerModel->UpdateAnimation(kDeltaTime);
	// 一番近い敵との距離で「怖さ」を決める(kFearFar で 0、kFearNear で 1)。怖いほどライトを持つ手が震える
	float fear = 0.0f;
	for (const Enemy* enemy : m_Enemies)
	{
		const float distance = (enemy->GetTransform().position - m_Player->GetTransform().position).Length();
		fear = (std::max)(fear, (std::clamp)((kFearFar - distance) / (kFearFar - kFearNear), 0.0f, 1.0f));
	}
	m_PlayerAnimator.SetFear(fear);
	m_PlayerAnimator.ApplyArm(*m_PlayerModel, *m_Player, caught, kDeltaTime);
	m_PlayerAnimator.DetectFootsteps(*m_PlayerModel, caught, kDeltaTime);

	const bool visible = !IsPlayerHidden();
	m_PlayerModel->SetVisible(visible);

	// 3. 手に持つ小物を、手の座標(モデル空間)× モデルのワールド行列 の位置に置く
	const DirectX::SimpleMath::Matrix itemWorld =
		m_PlayerAnimator.GetItemFrame() * m_PlayerModel->GetModelWorldMatrix();
	m_ItemWorld = itemWorld;
	// 銃はしまっている間も右太もものホルスターに見せる。ペンライトは左手か、しまっている間は胸のポーチ(PlayerAnimator が座標を求める)
	const DirectX::SimpleMath::Matrix& modelWorld = m_PlayerModel->GetModelWorldMatrix();
	if (m_FlashlightProp != nullptr)
	{
		m_FlashlightProp->SetWorld(m_PlayerAnimator.GetLightFrame() * modelWorld); // 懐中電灯はセンチメートルで作ってあるので、そのまま
		m_FlashlightProp->SetLightOn(m_Player->IsFlashlightOn());
		m_FlashlightProp->SetVisible(visible);
		// 敵の判定(光が見えるか)も、手に持ったライトのレンズと光の向きを使う
		m_Player->SetHeldLight(m_FlashlightProp->GetLensPosition(), m_FlashlightProp->GetBeamDirection());
	}
	if (m_GunProp != nullptr && m_GunProp->IsLoaded())
	{
		m_GunProp->SetWorldMatrixOverride(m_GunLocal * m_PlayerAnimator.GetGunFrame() * modelWorld);
		m_GunProp->SetVisible(visible);
	}
	if (m_HolsterProp != nullptr)
	{
		m_HolsterProp->SetWorld(m_PlayerAnimator.GetHolsterFrame() * modelWorld); // ホルスターの形は「しまった銃の座標」で作ってある
		m_HolsterProp->SetVisible(visible);
	}
	UpdateMagazines(modelWorld, visible, true);
}

void Game::UpdateMagazines(const DirectX::SimpleMath::Matrix& modelWorld, bool visible, bool holdingGun)
{
	using DirectX::SimpleMath::Matrix;
	using DirectX::SimpleMath::Vector3;
	// ---- 手・銃の中のマガジン: 小物の座標(PlayerAnimator が決める)に置く ----
	if (m_MagazineProp != nullptr && m_MagazineProp->IsLoaded())
	{
		Matrix frame;
		const bool shown = m_PlayerAnimator.GetMagazineFrame(frame);
		m_MagazineProp->SetWorldMatrixOverride(m_GunLocal * frame * modelWorld);
		m_MagazineProp->SetVisible(visible && holdingGun && shown);
	}
	if (m_DroppedMagazineProp == nullptr || !m_DroppedMagazineProp->IsLoaded())
	{
		Matrix unused;
		m_PlayerAnimator.ConsumeMagazineDrop(unused);
		return;
	}

	// ---- 古いマガジンが抜けた: そのときの位置から落とし始める ----
	Matrix dropFrame;
	if (m_PlayerAnimator.ConsumeMagazineDrop(dropFrame))
	{
		m_DroppedMagazineWorld = m_GunLocal * dropFrame * modelWorld;
		// 少し下向きの速さで抜け、横へ少しばらつく。マガジンの横の軸のまわりに回りながら落ちる
		const Vector3 side(m_DroppedMagazineWorld._11, m_DroppedMagazineWorld._12, m_DroppedMagazineWorld._13);
		m_DroppedMagazineVelocity = Vector3(0.0f, -0.6f, 0.0f) +
			Vector3(RecoilSpring::RandomSigned(m_DropSeed), 0.0f, RecoilSpring::RandomSigned(m_DropSeed)) * 0.15f;
		m_DroppedMagazineSpinAxis = side;
		m_DroppedMagazineSpinAxis.Normalize();
		m_DroppedMagazineSpin = 4.0f + 2.0f * RecoilSpring::RandomSigned(m_DropSeed);
		m_DroppedMagazineFloor = m_Player->GetTransform().position.y;
		m_DroppedMagazineTime = 0.0f;
		m_DroppedMagazineActive = true;
		m_DroppedMagazineLanded = false;
	}
	if (!m_DroppedMagazineActive)
	{
		m_DroppedMagazineProp->SetVisible(false);
		return;
	}

	// ---- 落とす: 重力で速くなり、マガジンの真ん中を中心に回る。一番低い角が床に着いたら止める ----
	Vector3 minimum, maximum;
	m_DroppedMagazineProp->GetLocalBounds(minimum, maximum);
	m_DroppedMagazineTime += kDeltaTime;
	if (!m_DroppedMagazineLanded)
	{
		m_DroppedMagazineVelocity.y -= 9.8f * kDeltaTime;
		const Vector3 center = Vector3::Transform((minimum + maximum) * 0.5f, m_DroppedMagazineWorld);
		m_DroppedMagazineWorld = m_DroppedMagazineWorld *
			Matrix::CreateTranslation(-center) *
			Matrix::CreateFromAxisAngle(m_DroppedMagazineSpinAxis, m_DroppedMagazineSpin * kDeltaTime) *
			Matrix::CreateTranslation(center + m_DroppedMagazineVelocity * kDeltaTime);
		float lowest = 1.0e9f;
		for (int corner = 0; corner < 8; ++corner)
		{
			const Vector3 local((corner & 1) ? maximum.x : minimum.x, (corner & 2) ? maximum.y : minimum.y,
				(corner & 4) ? maximum.z : minimum.z);
			lowest = (std::min)(lowest, Vector3::Transform(local, m_DroppedMagazineWorld).y);
		}
		if (lowest <= m_DroppedMagazineFloor)
		{
			m_DroppedMagazineWorld *= Matrix::CreateTranslation(0.0f, m_DroppedMagazineFloor - lowest, 0.0f);
			m_DroppedMagazineLanded = true;
		}
	}
	// 6 秒たったら消す
	if (m_DroppedMagazineTime > 6.0f)
	{
		m_DroppedMagazineActive = false;
	}
	m_DroppedMagazineProp->SetWorldMatrixOverride(m_DroppedMagazineWorld);
	m_DroppedMagazineProp->SetVisible(m_DroppedMagazineActive);
}

// 拳銃のモデルの大きさと向きを、手に持てるように直す(読み込んだ後に 1 回)
void Game::SetupGunProp()
{
	if (m_GunProp == nullptr || !m_GunProp->IsLoaded())
	{
		return;
	}
	DirectX::SimpleMath::Vector3 minimum, maximum;
	if (!m_GunProp->GetLocalBounds(minimum, maximum))
	{
		return;
	}
	// このモデルの座標: 銃口が -Z、スライドの上が +Y、原点はグリップの下。単位は独自(全長が約 1000)。
	// 1. 握る位置(モデルの単位)を原点へ動かす。手の中心(中指と薬指の間)が来る所なので、
	//    グリップの真ん中より少し上(用心金のすぐ下)。グリップは下へ行くほど後ろへ傾いている。
	// 2. 全長が kGunLength(cm)になるように縮める
	// 3. 180 度回して、銃口を +Z(手の座標の正面)へ向ける
	const DirectX::SimpleMath::Vector3 size = maximum - minimum;
	const float length = (std::max)(size.x, (std::max)(size.y, size.z));
	const DirectX::SimpleMath::Vector3 grip(0.0f, 210.0f, -30.0f);
	m_GunLocal = DirectX::SimpleMath::Matrix::CreateTranslation(-grip) *
		DirectX::SimpleMath::Matrix::CreateScale(kGunLength / length) *
		DirectX::SimpleMath::Matrix::CreateRotationY(3.14159265f);

	// 読み込みの記録(大きさの合わせ方が正しいか確かめられるように)
	char message[160];
	std::snprintf(message, sizeof(message), "Gun prop: length %.1f -> scale %.5f (%.1f cm)\n", length, kGunLength / length, kGunLength);
	OutputDebugStringA(message);
	std::printf("%s", message);
	std::fflush(stdout);
}
// リロードを始める。始められたら、マガジンを抜く音を鳴らす
bool Game::BeginReload()
{
	const bool empty = m_Gun.GetMagazine() <= 0;
	if (!m_Gun.StartReload())
	{
		return false;
	}
	m_ReloadFromEmpty = empty;
	m_ReloadSoundStage = 0;
	m_Sound.Play(SoundEffects::Id::MagazineOut, 0.8f);
	return true;
}

// 足音: 足が床に着いた瞬間に 1 歩鳴らす。走ると大きく、しゃがむと小さく、構えて歩くとやや小さい
void Game::UpdateFootsteps()
{
	if (m_Player == nullptr)
	{
		return;
	}
	const bool playing = m_State == State::Playing;
	int steps = 0;
	if (m_PlayerModel != nullptr && m_PlayerModel->IsLoaded())
	{
		// アニメーションの足首が床に着いた回数(遊んでいないときも取り出して、ためないようにする)
		steps = m_PlayerAnimator.TakeFootsteps();
	}
	else if (playing && m_Player->IsGrounded())
	{
		// モデルがないとき(仮の体)は、歩いた距離で鳴らす
		const Player::MoveState state = m_Player->GetMoveState();
		const float stride = state == Player::MoveState::Run ? 1.1f :
			(state == Player::MoveState::CrouchWalk ? 0.5f : 0.75f);
		m_StepDistance += m_Player->GetHorizontalSpeed() * kDeltaTime;
		while (m_StepDistance >= stride)
		{
			m_StepDistance -= stride;
			++steps;
		}
	}
	if (!playing || steps == 0)
	{
		return;
	}

	const SoundEffects::Settings& sound = m_Sound.GetSettings();
	float volume = sound.walkStepVolume;
	switch (m_Player->GetMoveState())
	{
	case Player::MoveState::Run: volume = sound.runStepVolume; break;
	case Player::MoveState::Crouch:
	case Player::MoveState::CrouchWalk: volume = sound.crouchStepVolume; break;
	default: break;
	}
	if (m_Player->IsAiming())
	{
		volume = sound.aimStepVolume;
	}
	for (int i = 0; i < steps; ++i)
	{
		m_Sound.PlayFootstep(volume);
	}
}

// 持ち替え(Q)と懐中電灯のスイッチ(F)の音。前のフレームと比べて変わったら鳴らす
void Game::UpdateItemSounds()
{
	const int equipment = m_Player->IsGunInHand() ? 1 : 0; // 銃をホルスターから抜いた・しまった瞬間に鳴らす
	const bool flashlightOn = m_Player->IsFlashlightOn();
	if (equipment != m_LastEquipment)
	{
		m_Sound.Play(SoundEffects::Id::Holster, 0.6f);
	}
	else if (flashlightOn != m_LastFlashlightOn)
	{
		m_Sound.Play(SoundEffects::Id::FlashlightClick, 0.7f);
	}
	m_LastEquipment = equipment;
	m_LastFlashlightOn = flashlightOn;
}

// 銃口の位置(ワールド)。モデルがないときは、体の前の胸の高さ
DirectX::SimpleMath::Vector3 Game::GetMuzzlePosition() const
{
	if (m_PlayerModel != nullptr && m_PlayerModel->IsLoaded())
	{
		// 手に持つ小物の座標(握る位置が原点、cm)の中で、銃口がある所
		return DirectX::SimpleMath::Vector3::Transform(m_Gun.GetSettings().muzzleOffset, m_ItemWorld);
	}
	return m_Player->GetEyePosition() + DirectX::SimpleMath::Vector3(0.0f, -0.3f, 0.0f) + m_Player->GetFacing() * 0.5f;
}

// 撃つ・リロード。撃てるのは、遊んでいる間に銃を構えきっているときだけ
void Game::UpdateGun()
{
	if (m_Player == nullptr)
	{
		return;
	}
	const bool playing = m_State == State::Playing;
	const bool holdingGun = m_Player->IsGunInHand() && !m_Player->IsSwapping() && !m_Player->IsLightSwapping(); // 銃・ペンライトの出し入れの途中は撃たない・リロードしない
	const bool aiming = playing && m_Player->IsAiming();
	m_Gun.Update(kDeltaTime, aiming, m_Player->GetHorizontalSpeed() > 0.3f);
	m_LastShotAge += kDeltaTime;

	// リロードの音: 抜く(BeginReload)→ 差さった → 弾が 0 からなら最後にスライドを引く。
	// 時刻はリロードの動き(PlayerAnimator)と同じ
	if (m_Gun.IsReloading())
	{
		const float progress = m_Gun.GetReloadProgress();
		const PlayerAnimator::Settings& reload = m_PlayerAnimator.GetSettings();
		if (m_ReloadSoundStage < 1 && progress >= reload.reloadInsertAt)
		{
			m_Sound.Play(SoundEffects::Id::MagazineIn, 0.8f);
			m_ReloadSoundStage = 1;
		}
		if (m_ReloadSoundStage < 2 && m_ReloadFromEmpty && progress >= reload.reloadRackAt)
		{
			m_Sound.Play(SoundEffects::Id::SlideRack, 0.8f);
			m_ReloadSoundStage = 2;
		}
	}

	// RT は押した瞬間だけ撃つ(押しっぱなしで連射しない)
	const bool rightTrigger = Input::GetRightTrigger() > 0.5f;
	const bool rightTriggerPressed = rightTrigger && !m_RightTriggerHeld;
	m_RightTriggerHeld = rightTrigger;

	const bool inputEnabled = !(m_ImGuiInitialized && ImGui::GetIO().WantCaptureKeyboard);
	if (!playing || !holdingGun || !inputEnabled)
	{
		return;
	}

	if (Input::GetKeyTrigger(VK_R) || Input::GetButtonTrigger(XINPUT_X))
	{
		BeginReload();
	}

	const bool fire = Input::GetKeyTrigger(VK_LBUTTON) || rightTriggerPressed;
	if (!fire || !aiming)
	{
		return;
	}
	// 構えが上がりきるまでは撃てない(モデルがないときは、構えたらすぐ撃てる)
	const bool raised = m_PlayerModel == nullptr || !m_PlayerModel->IsLoaded() ||
		m_PlayerAnimator.GetAimWeight() >= m_Gun.GetSettings().minAimWeight;
	if (!raised)
	{
		return;
	}
	switch (m_Gun.TryFire())
	{
	case Gun::FireResult::Fired:
		m_Sound.PlayVaried(SoundEffects::Id::Gunshot, 1.0f, 0.03f);
		FireShot();
		break;
	case Gun::FireResult::Empty:
		// 弾切れ: カチッ。予備があれば自動でリロードする。なければ知らせる
		m_Sound.Play(SoundEffects::Id::DryFire, 0.8f);
		if (!BeginReload())
		{
			m_HUD.ShowMessage(u8"弾がない", 2.0f);
		}
		break;
	default:
		break;
	}
}

// 壁(当たり判定の箱)と、立っている敵の体(カプセル)のうち、一番近くで当たったもの
Game::ShotHit Game::TraceShot(const DirectX::SimpleMath::Vector3& origin,
	const DirectX::SimpleMath::Vector3& direction, float maxDistance) const
{
	ShotHit result;
	result.distance = maxDistance;
	result.point = origin + direction * maxDistance;
	RaycastHit wall;
	if (m_Collision.Raycast(origin, direction, maxDistance, &wall))
	{
		result.hit = true;
		result.distance = wall.distance;
		result.point = wall.point;
	}
	for (int i = 0; i < static_cast<int>(m_Enemies.size()); ++i)
	{
		const Enemy* enemy = m_Enemies[i];
		if (!enemy->IsShootable())
		{
			continue; // 倒れている敵には当たらない
		}
		float distance = 0.0f;
		DirectX::SimpleMath::Vector3 normal;
		if (Collision::RayVsCapsule(origin, direction, result.distance, enemy->GetHitCapsule(), distance, normal) &&
			distance < result.distance)
		{
			result.hit = true;
			result.distance = distance;
			result.point = origin + direction * distance;
			result.enemy = i;
			// 頭のてっぺんから headSize までに当たったら頭
			const float top = enemy->GetTransform().position.y + enemy->GetSettings().height;
			result.head = result.point.y >= top - m_Gun.GetSettings().headSize;
		}
	}
	return result;
}

// 1 発撃つ
//   1. 狙いの向き(画面の真ん中)を、散らばりの円の中で少しずらす
//   2. カメラからその向きへ弾を飛ばし、画面の真ん中あたりに見えている「当たる所」を決める
//   3. 実際の弾は銃口からそこへ飛ばす(肩越しには見えても、銃口との間に壁があれば壁に当たる)
//   4. 敵に当たったらダメージ(頭は大きい)。ひるむか倒れる
//   5. 銃声: 近くの敵ほど大きく聞こえ、撃った場所を調べに来る(壁越しなら小さい)
//   6. 反動: 上半身とカメラが一瞬跳ね上がる
void Game::FireShot()
{
	using DirectX::SimpleMath::Vector3;
	const Gun::Settings& gun = m_Gun.GetSettings();
	const Vector3 muzzle = GetMuzzlePosition();
	const Vector3 eye = m_Camera.GetPosition();
	Vector3 aim = m_Camera.GetForward();
	aim.Normalize();

	// ---- 1. 散らばり: 円の中に均等にばらつくよう、半径は乱数の平方根 ----
	static std::mt19937 random(std::random_device{}());
	std::uniform_real_distribution<float> unit(0.0f, 1.0f);
	const float spreadAngle = m_Gun.GetSpreadRadians() * std::sqrt(unit(random));
	const float around = 2.0f * kPi * unit(random);
	Vector3 side = aim.Cross(Vector3(0.0f, 1.0f, 0.0f));
	if (side.LengthSquared() < 0.0001f)
	{
		side = Vector3(1.0f, 0.0f, 0.0f); // 真上・真下を向いているとき
	}
	side.Normalize();
	Vector3 up = side.Cross(aim);
	up.Normalize();
	Vector3 direction = aim + (side * std::cos(around) + up * std::sin(around)) * std::tan(spreadAngle);
	direction.Normalize();

	// ---- 2. カメラから。カメラと体の間にある物に当たらないよう、銃口の横あたりから始める ----
	const float skip = (std::max)(0.0f, (muzzle - eye).Dot(direction));
	const ShotHit target = TraceShot(eye + direction * skip, direction, gun.range);

	// ---- 3. 銃口から、決めた所へ ----
	Vector3 toTarget = target.point - muzzle;
	const float length = toTarget.Length();
	ShotHit shot = target;
	if (length > 0.01f)
	{
		toTarget /= length;
		shot = TraceShot(muzzle, toTarget, length + 0.05f);
	}
	else
	{
		toTarget = direction;
	}
	m_LastShotStart = muzzle;
	m_LastShot = shot;
	m_LastShotAge = 0.0f;

	// ---- 4. 敵に当たった ----
	const DirectX::SimpleMath::Vector3 shooter = m_Player->GetTransform().position;
	if (shot.enemy >= 0)
	{
		Enemy* enemy = m_Enemies[shot.enemy];
		const bool down = enemy->TakeHit(shooter, toTarget, shot.head ? gun.headDamage : gun.bodyDamage, shot.head);
		m_Gun.NotifyHit();
		std::printf("Shot: enemy %d %s, health %d%s\n", shot.enemy + 1, shot.head ? "head" : "body",
			enemy->GetHealth(), down ? " -> down" : "");
	}
	else
	{
		std::printf("Shot: %s at %.1f m\n", shot.hit ? "wall" : "nothing", shot.distance);
	}

	// ---- 5. 銃声 ----
	for (int i = 0; i < static_cast<int>(m_Enemies.size()); ++i)
	{
		Enemy* enemy = m_Enemies[i];
		if (i == shot.enemy || !enemy->IsShootable())
		{
			continue; // 撃たれた敵はもう知っている。倒れている敵には聞こえない
		}
		const Vector3 toEar = enemy->GetEyePosition() - muzzle;
		const float distance = toEar.Length();
		if (distance >= gun.noiseRadius || distance < 0.001f)
		{
			continue;
		}
		float strength = gun.noiseStrength * (1.0f - distance / gun.noiseRadius);
		if (m_Collision.Raycast(muzzle, toEar / distance, distance, nullptr))
		{
			strength *= gun.noiseWallFactor; // 壁越し
		}
		enemy->ReportStimulus(shooter, strength);
		std::printf("Shot: enemy %d heard it (%.1f m, +%.2f) -> suspicion %.2f\n", i + 1, distance, strength,
			enemy->GetSuspicion());
	}
	std::fflush(stdout);

	// ---- 6. 反動 ----
	m_PlayerAnimator.Kick();
	m_ThirdPerson.Kick(gun.recoilCameraDeg * (kPi / 180.0f));
}

// デバッグ用: プレイヤーを部屋(カメラの範囲)の真ん中へ移す
void Game::WarpToRoom(int shot)
{
	const auto& shots = m_Stage.GetShots();
	if (m_Player == nullptr || shot < 0 || shot >= static_cast<int>(shots.size()))
	{
		return;
	}
	const CameraShot& room = shots[shot];
	m_Player->GetTransform().position = DirectX::SimpleMath::Vector3(
		(room.minX + room.maxX) * 0.5f, 0.0f, (room.minZ + room.maxZ) * 0.5f);
}

const char* Game::GetStateName() const
{
	switch (m_State)
	{
	case State::Title: return u8"タイトル";
	case State::Playing: return u8"プレイ中";
	case State::GameOver: return u8"ゲームオーバー";
	case State::Clear: return u8"クリア";
	}
	return "?";
}

// ドアの開け閉めに合わせて、敵の大きさで通れる地点どうしをつなぎ直す
void Game::RebuildWaypoints()
{
	// 敵はみんな同じ大きさなので、1 体目の大きさで調べた道を全員で使う
	if (!m_Enemies.empty())
	{
		m_Waypoints.Build(m_Collision, m_Enemies.front()->GetAgent(), kWaypointLinkDistance);
		m_Waypoints.PrintReport();
	}
}

// 追いかけている敵が 1 体でもいるか(画面に「追われている」を出すため)
bool Game::IsAnyEnemyChasing() const
{
	for (const Enemy* enemy : m_Enemies)
	{
		if (enemy->GetState() == Enemy::State::Chase)
		{
			return true;
		}
	}
	return false;
}

// カメラを決める。優先順位:
//   ImGui の手動カメラ > 見下ろしのデバッグカメラ > 部屋の固定カメラ(切り替えたとき)> 三人称カメラ
void Game::UpdateCamera()
{
	if (m_Player == nullptr)
	{
		return;
	}

	// プレイヤーがいる部屋(画面に部屋の名前を出すため)と、固定カメラの選択は、
	// どのカメラを使っている間も続けておく(切り替えたとき、すぐに正しいカメラになるように)
	const DirectX::SimpleMath::Vector3 playerPosition = m_Player->GetTransform().position;
	m_RoomShot = m_Stage.FindShot(playerPosition, m_RoomShot);
	m_CameraDirector.Update(m_Stage, playerPosition);

	// ---- 三人称カメラ ----
	// 遊んでいる間はマウスカーソルを固定して隠し、マウスを動かすだけで視点を回す(クリック不要)。
	// デバッグ画面の ImGui を触るときは Tab でカーソルを出す(そのあいだはマウスで視点は回らない)。
	const bool thirdPerson = UsesThirdPerson();
	const bool playing = m_State == State::Playing;
	ThirdPersonCamera::Settings& cameraSettings = m_ThirdPerson.GetSettings();
	const DirectX::SimpleMath::Vector2 look = m_Look.Update(
		Application::GetWindow(),
		thirdPerson && playing && !m_CursorFree,
		cameraSettings.mouseSensitivity,
		cameraSettings.stickSpeed,
		kDeltaTime);
	if (m_ImGuiInitialized)
	{
		// カーソルを隠している間は、ImGui にマウスを使わせない
		// (カーソルの形を変えさせない、真ん中にあるウィンドウを勝手にクリックさせない)
		ImGuiIO& io = ImGui::GetIO();
		if (m_Look.IsLocked())
		{
			io.ConfigFlags |= ImGuiConfigFlags_NoMouseCursorChange | ImGuiConfigFlags_NoMouse;
		}
		else
		{
			io.ConfigFlags &= ~(ImGuiConfigFlags_NoMouseCursorChange | ImGuiConfigFlags_NoMouse);
		}
	}
	// 銃を構えている間は、カメラが肩へ寄り、視点をゆっくり回す
	m_ThirdPerson.SetAiming(playing && m_Player->IsAiming());
	m_ThirdPerson.Update(
		kDeltaTime,
		(thirdPerson && playing) ? look : DirectX::SimpleMath::Vector2(0.0f, 0.0f),
		m_Player->GetEyePosition(),
		m_Player->GetTransform().rotation.y,
		playing && m_Player->GetHorizontalSpeed() > 0.5f,
		m_Collision);

	const auto& cameraDebug = m_DebugUI.GetCameraSettings();
	const auto& view = m_DebugUI.GetPlayerViewSettings();
	if (m_ShowDebug && cameraDebug.editPose)
	{
		// ImGui で位置と見る点を手で決める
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
	else if (m_ShowDebug && view.followCamera)
	{
		// プレイヤーの後ろ上からついていく(全体を見たいときのデバッグ用)
		const DirectX::SimpleMath::Vector3 target =
			playerPosition + DirectX::SimpleMath::Vector3(0.0f, 1.0f, 0.0f);
		const DirectX::SimpleMath::Vector3 eye = target +
			DirectX::SimpleMath::Vector3(0.0f, view.cameraHeight, -view.cameraDistance);
		m_Camera.SetPose(eye, target);
	}
	else if (view.fixedCameras)
	{
		m_CameraDirector.Apply(m_Camera);
	}
	else
	{
		m_ThirdPerson.Apply(m_Camera);
	}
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
		const bool heldModel = m_PlayerModel != nullptr && m_PlayerModel->IsLoaded() && m_FlashlightProp != nullptr;
		// 3D モデルがあるときは、手に持った懐中電灯のレンズから光を出す。ないときは体の前から。
		flashPosition = heldModel ? m_FlashlightProp->GetLensPosition() : m_Player->GetFlashlightPosition();
		flashDirection = heldModel ? m_FlashlightProp->GetBeamDirection() : m_Player->GetFlashlightDirection();
		flashOn = flashOn && m_Player->IsFlashlightOn(); // ペンライトは左手なので、銃を持っていても点けられる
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
	if (flashOn)
	{
		// 色 × 強さ(光は距離の 2 乗で弱まるので、近くで今までより明るく、遠くで暗い)
		m_Lighting.SetFlashColor(DirectX::SimpleMath::Vector3(lighting.flashTint) * lighting.flashIntensity);
	}
	// 光の模様(芯・輪・うすい広がり・ムラ)と、光が半分に弱まる距離
	m_Lighting.SetFlashShape(
		DirectX::XMFLOAT4(lighting.flashCore, lighting.flashRingAt, lighting.flashRingWidth, lighting.flashSpill),
		DirectX::XMFLOAT4(lighting.flashRingStrength, lighting.flashWobble, lighting.flashHalfDistance, 0.0f));
	m_Lighting.SetSpecular(lighting.specularShininess, lighting.specularStrength);

	// 銃口の光: 撃った瞬間だけ、銃口から全方向へ明るく光る(暗い部屋が一瞬見える)。
	// 敵の明るさの判定にも入るので、暗い所で撃っても、その一瞬は姿が見られる
	// タイトル画面の間は、同じ 1 つの点の光をランタンに使う(タイトルでは銃を撃たない)
	const float muzzleFlash = m_Gun.GetFlashAmount();
	const bool lanternLit = m_State == State::Title && m_Title.bulbLevel > 0.0f;
	if (m_LanternProp != nullptr)
	{
		// 炎は明滅に合わせて光る(火が消えている間とゲーム中は光らない)
		m_LanternProp->SetEmissiveTint(kFlameColor * (lanternLit ? 2.0f * m_Title.bulbLevel : 0.0f));
	}
	if (lanternLit)
	{
		// 懐中電灯のスポットライトを、ランタンの炎から出る光として使う(影と光の筋がそのまま出る)。
		// ランタンが揺れると光の向きも変わるので、壁に落ちた枠の影が左右に振れる
		DirectX::SimpleMath::Vector3 bulbPosition;
		DirectX::SimpleMath::Vector3 bulbDirection;
		GetBulbLight(bulbPosition, bulbDirection);
		const DirectX::SimpleMath::Vector3 bulbLight = kBulbColor * (kBulbIntensity * m_Title.bulbLevel);
		m_Lighting.SetFlashPosition(bulbPosition);
		m_Lighting.SetFlashDirection(bulbDirection);
		m_Lighting.SetFlashRange(kBulbRange);
		m_Lighting.SetFlashConeAngles(kBulbConeInnerDeg, kBulbConeOuterDeg);
		// ランタンの光は輪もムラもない、ぼやっとした円。距離ではほとんど弱めない(今までの見た目のまま)
		m_Lighting.SetFlashShape(DirectX::XMFLOAT4(0.75f, 0.5f, 0.1f, 0.0f), DirectX::XMFLOAT4(0.0f, 0.0f, 100.0f, 0.0f));
		m_Lighting.SetFlashColor(bulbLight * kBulbSpotShare);
		m_Lighting.SetPointLight(bulbPosition, bulbLight * kLanternGlowShare, kLanternGlowRange);
	}
	else if (muzzleFlash > 0.0f && m_Player != nullptr)
	{
		const Gun::Settings& gun = m_Gun.GetSettings();
		m_Lighting.SetPointLight(GetMuzzlePosition(),
			DirectX::SimpleMath::Vector3(1.0f, 0.75f, 0.45f) * (gun.flashIntensity * muzzleFlash),
			gun.flashRange);
	}
	else
	{
		m_Lighting.SetPointLight(DirectX::SimpleMath::Vector3(0.0f, 0.0f, 0.0f),
			DirectX::SimpleMath::Vector3(0.0f, 0.0f, 0.0f), 1.0f);
	}

	// 懐中電灯の跳ね返り: 光が当たった壁の少し手前に、壁の色に染まった弱い点の光を置く。
	// 照らしていない床や自分の体がうっすら明るくなる(本物は光が壁で跳ね返って周りも照らす)。
	// 敵の明るさの判定にも入る(壁を照らすと、跳ね返った光で自分の姿も見られやすくなる)
	{
		DirectX::SimpleMath::Vector3 targetPos = m_BouncePos;
		DirectX::SimpleMath::Vector3 targetColor(0.0f, 0.0f, 0.0f);
		RaycastHit hit;
		if (flashOn && !lanternLit && lighting.bounceEnabled &&
			m_Collision.Raycast(flashPosition, flashDirection, lighting.bounceReach, &hit))
		{
			const float nearFactor = 1.0f - hit.distance / (std::max)(lighting.bounceReach, 0.01f); // 近い壁ほど強く
			targetPos = hit.point + hit.normal * lighting.bounceWallOffset;
			targetColor = m_Lighting.GetFlashColor() * DirectX::SimpleMath::Vector3(lighting.bounceTint) *
				(lighting.bounceStrength * nearFactor * nearFactor);
		}
		// 当たる壁が変わった瞬間に光が飛ばないよう、少しずつ近づける(消えるときは色だけ 0 へ)
		const float follow = 1.0f - std::exp(-kBounceFollowRate * kDeltaTime);
		if (m_BounceColor.LengthSquared() < 0.000001f)
		{
			m_BouncePos = targetPos; // 光っていない間は、次に光る所へすぐ移す
		}
		m_BouncePos += (targetPos - m_BouncePos) * follow;
		m_BounceColor += (targetColor - m_BounceColor) * follow;
		m_Lighting.SetBounceLight(m_BouncePos, m_BounceColor, lighting.bounceRange);
	}

	// ステージの明かり(炎の揺らぎ・電球のちらつき)。敵が見る明るさにも入る
	m_StageLights.Update(kDeltaTime, true);

	// 自動露出: カメラの見ている所の明るさを 9 本のレイで測り、目が慣れるように露出を少しずつ変える
	// (ライトの値が全部決まってから測る。敵の判定やペンライトの出し入れは露出の影響を受けない)
	float targetExposure = lighting.exposure;
	if (lighting.autoExposure)
	{
		const DirectX::SimpleMath::Vector3 eye = m_Camera.GetPosition();
		const DirectX::SimpleMath::Vector3 forward = m_Camera.GetForward();
		DirectX::SimpleMath::Vector3 right = DirectX::SimpleMath::Vector3::Up.Cross(forward);
		right.Normalize();
		const DirectX::SimpleMath::Vector3 up = forward.Cross(right);
		float logSum = 0.0f;
		for (int y = -1; y <= 1; ++y)
		{
			for (int x = -1; x <= 1; ++x)
			{
				DirectX::SimpleMath::Vector3 direction = forward + right * (0.35f * x) + up * (0.25f * y);
				direction.Normalize();
				RaycastHit hit;
				const DirectX::SimpleMath::Vector3 point = m_Collision.Raycast(eye, direction, kExposureRayLength, &hit)
					? hit.point + hit.normal * 0.05f
					: eye + direction * kExposureRayLength;
				// log で平均する(ランタンが 1 つ見えただけで、平均が引っぱられないように)
				logSum += std::log(0.001f + m_Lighting.SampleBrightness(point));
			}
		}
		const float average = std::exp(logSum / 9.0f);
		targetExposure = lighting.exposureKey / (std::max)(average, 0.0001f);
		targetExposure = std::pow(targetExposure, lighting.exposureAdapt); // 一部だけ合わせる(暗い所は暗いまま)
		targetExposure = (std::clamp)(targetExposure, lighting.exposureMin, (std::max)(lighting.exposureMin, lighting.exposureMax));
	}
	// 明るい所に出たときは速く、暗さに慣れるのはゆっくり(本物の目と同じ)
	const float exposureSpeed = targetExposure < m_Exposure ? lighting.exposureDownSpeed : lighting.exposureUpSpeed;
	m_Exposure += (targetExposure - m_Exposure) * (1.0f - std::exp(-exposureSpeed * kDeltaTime));
	m_Lighting.SetExposure(m_Exposure);

	// ほこりの粒は、ライトの位置・向きが決まってから動かす(タイトルの電球の光には出さない)
	DustMotes::Settings& dust = m_DustMotes.GetSettings();
	const bool dustEnabled = dust.enabled;
	dust.enabled = dustEnabled && !lanternLit;
	m_DustMotes.Update(m_Lighting, m_Collision, kDeltaTime);
	dust.enabled = dustEnabled;
}

// 当たり判定・プレイヤー・敵などのデバッグ用の線を描く
void Game::DrawDebugShapes()
{
	// UIで変更された値からデバッグ形状を生成
	const auto& debug = m_DebugUI.GetDebugDrawSettings();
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

	// 当たり判定の箱(黄色。開いたドアなど無効な箱は描かない)、
	// プレイヤー、正面のレイ(当たったら赤、何もなければ灰色)
	const auto& playerView = m_DebugUI.GetPlayerViewSettings();
	if (playerView.showColliders)
	{
		const auto& boxes = m_Collision.GetBoxes();
		for (int i = 0; i < static_cast<int>(boxes.size()); ++i)
		{
			if (m_Collision.IsBoxEnabled(i))
			{
				m_DebugDraw.AddBox(boxes[i].min, boxes[i].max,
					DirectX::SimpleMath::Color(1.0f, 0.85f, 0.2f, 1.0f));
			}
		}
	}
	// 手に持つ小物の座標(赤 = 右、緑 = 上、青 = 銃口・光の向き。長さ 15cm)
	if (m_PlayerModel != nullptr && m_PlayerModel->IsLoaded())
	{
		const DirectX::SimpleMath::Vector3 origin = DirectX::SimpleMath::Vector3::Transform(
			DirectX::SimpleMath::Vector3(0.0f, 0.0f, 0.0f), m_ItemWorld);
		auto axis = [&](float x, float y, float z, const DirectX::SimpleMath::Color& color)
		{
			m_DebugDraw.AddLine(origin, DirectX::SimpleMath::Vector3::Transform(
				DirectX::SimpleMath::Vector3(x, y, z), m_ItemWorld), color);
		};
		axis(15.0f, 0.0f, 0.0f, DirectX::SimpleMath::Color(1.0f, 0.2f, 0.2f, 1.0f));
		axis(0.0f, 15.0f, 0.0f, DirectX::SimpleMath::Color(0.2f, 1.0f, 0.2f, 1.0f));
		axis(0.0f, 0.0f, 15.0f, DirectX::SimpleMath::Color(0.3f, 0.5f, 1.0f, 1.0f));
		// 銃口(橙の小さな球)。弾はここから飛ぶ
		if (m_Player != nullptr && m_Player->GetEquipment() == Player::Equipment::Gun)
		{
			m_DebugDraw.AddSphere(GetMuzzlePosition(), 0.015f, DirectX::SimpleMath::Color(1.0f, 0.6f, 0.1f, 1.0f), 8, 4);
		}
	}
	// 最後に撃った弾(2 秒間): 銃口から当たった所まで。敵に当たったら赤、それ以外は黄色
	if (m_LastShotAge < 2.0f)
	{
		const DirectX::SimpleMath::Color shotColor = m_LastShot.enemy >= 0
			? DirectX::SimpleMath::Color(1.0f, 0.2f, 0.2f, 1.0f)
			: DirectX::SimpleMath::Color(1.0f, 0.9f, 0.3f, 1.0f);
		m_DebugDraw.AddLine(m_LastShotStart, m_LastShot.point, shotColor);
		if (m_LastShot.hit)
		{
			m_DebugDraw.AddSphere(m_LastShot.point, m_LastShot.head ? 0.08f : 0.05f, shotColor, 8, 4);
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
	for (int i = 0; i < static_cast<int>(m_Enemies.size()); ++i)
	{
		// 「選んだ敵だけ」のときは、敵タブで選んでいる 1 体の線だけを描く(重なって見づらいとき用)
		if (enemyView.selectedOnly && i != m_DebugUI.GetSelectedEnemy())
		{
			continue;
		}
		m_Enemies[i]->AddDebugShapes(m_DebugDraw, enemyView.showPath, enemyView.showVision);
	}
}
