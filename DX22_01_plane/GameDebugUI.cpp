#include "GameDebugUI.h"

#include <Windows.h>

#include <algorithm>
#include <cstdio>
#include <string>

#include "Collision.h"
#include "Enemy.h"
#include "Gun.h"
#include "Player.h"
#include "SoundEffects.h"
#include "Stage.h"
#include "WaypointGraph.h"
#include "imgui.h"

// =============================================================================
// 日本語の表示について
//
// ・ImGui は UTF-8 の文字列しか正しく表示できない。Visual Studio は普通の "日本語" を
//   Shift-JIS に変換してしまうので、日本語の文字列は必ず u8"日本語" と書く
//   (C++17 では u8"" は UTF-8 の const char[] になり、そのまま ImGui に渡せる)。
// ・フォントは LoadJapaneseFont で Windows に入っているものを読み込む。
//   読み込む漢字は常用漢字などの約 3000 字だけなので、「蔽」「錐」「閾」のような
//   難しい字や、「→」「○」などの記号は出ない(? になる)。使わないように注意。
// ・ウィンドウ名の "表示名###ID" は、### より後ろを ID として使う ImGui の書き方。
//   英語のころと ID を同じにしておくと、imgui.ini に保存された位置がそのまま使える。
// =============================================================================

namespace
{
	// 敵の状態の表示名(日本語と、コード上の名前を並べる)
	const char* StateLabel(Enemy::State state)
	{
		switch (state)
		{
		case Enemy::State::Patrol: return u8"巡回(Patrol)";
		case Enemy::State::Alert: return u8"警戒(Alert)";
		case Enemy::State::Investigate: return u8"調査(Investigate)";
		case Enemy::State::Chase: return u8"追跡(Chase)";
		case Enemy::State::Lost: return u8"見失い(Lost)";
		case Enemy::State::Stagger: return u8"ひるみ(Stagger)";
		case Enemy::State::Down: return u8"倒れている(Down)";
		}
		return "?";
	}

	const char* MoveStatusLabel(Enemy::MoveStatus status)
	{
		switch (status)
		{
		case Enemy::MoveStatus::Idle: return u8"停止";
		case Enemy::MoveStatus::Moving: return u8"移動中";
		case Enemy::MoveStatus::Arrived: return u8"到着";
		case Enemy::MoveStatus::NoPath: return u8"経路なし";
		}
		return "?";
	}

	const char* PlayerStateLabel(Player::MoveState state)
	{
		switch (state)
		{
		case Player::MoveState::Idle: return u8"待機(Idle)";
		case Player::MoveState::Walk: return u8"歩き(Walk)";
		case Player::MoveState::Run: return u8"走り(Run)";
		case Player::MoveState::Crouch: return u8"しゃがみ(Crouch)";
		case Player::MoveState::CrouchWalk: return u8"しゃがみ歩き(CrouchWalk)";
		case Player::MoveState::Fall: return u8"落下(Fall)";
		}
		return "?";
	}

	const char* YesNo(bool value)
	{
		return value ? u8"はい" : u8"いいえ";
	}

	const char* SeenLabel(bool visible)
	{
		return visible ? u8"見える" : u8"隠れ";
	}
}

bool GameDebugUI::LoadJapaneseFont(float size)
{
	// Windows のフォントフォルダ(普通は C:\Windows\Fonts)から、
	// メイリオ → 游ゴシック → MS ゴシック の順に探して、最初に見つかったものを使う。
	char windowsDirectory[MAX_PATH] = {};
	if (GetWindowsDirectoryA(windowsDirectory, MAX_PATH) == 0)
	{
		return false;
	}

	const char* candidates[] = { "meiryo.ttc", "YuGothM.ttc", "msgothic.ttc" };
	ImGuiIO& io = ImGui::GetIO();
	for (const char* fileName : candidates)
	{
		const std::string path = std::string(windowsDirectory) + "\\Fonts\\" + fileName;
		// ファイルがないと ImGui の中で assert になるので、先に存在を確かめる
		if (GetFileAttributesA(path.c_str()) == INVALID_FILE_ATTRIBUTES)
		{
			continue;
		}

		ImFontConfig config;
		config.FontNo = 0; // .ttc は複数のフォントをまとめたファイル。1 番目を使う
		if (io.Fonts->AddFontFromFileTTF(path.c_str(), size, &config,
			io.Fonts->GetGlyphRangesJapanese()) != nullptr)
		{
			return true;
		}
	}

	OutputDebugStringA("Japanese font not found. ImGui uses its default font.\n");
	return false;
}

ImFont* GameDebugUI::LoadDisplayFont(const char* text, float size)
{
	char windowsDirectory[MAX_PATH] = {};
	if (GetWindowsDirectoryA(windowsDirectory, MAX_PATH) == 0)
	{
		return nullptr;
	}

	// 読み込む字の範囲。ImGui は文字の画像を作るとき(最初のフレーム)までこの配列を読むので、
	// 関数を抜けても消えないように static で持つ
	static ImVector<ImWchar> ranges;
	ranges.clear();
	ImFontGlyphRangesBuilder builder;
	builder.AddText(text);
	builder.BuildRanges(&ranges);

	// 游明朝(太め → 普通)→ MS 明朝 → ゴシック体の順に探す。ホラーの題名なので明朝体を優先する
	const char* candidates[] = { "yumindb.ttf", "yumin.ttf", "msmincho.ttc", "meiryo.ttc", "YuGothM.ttc", "msgothic.ttc" };
	ImGuiIO& io = ImGui::GetIO();
	for (const char* fileName : candidates)
	{
		const std::string path = std::string(windowsDirectory) + "\\Fonts\\" + fileName;
		if (GetFileAttributesA(path.c_str()) == INVALID_FILE_ATTRIBUTES)
		{
			continue;
		}
		ImFontConfig config;
		config.FontNo = 0;
		if (ImFont* font = io.Fonts->AddFontFromFileTTF(path.c_str(), size, &config, ranges.Data))
		{
			return font;
		}
	}
	return nullptr;
}

// =============================================================================
// 「デバッグ」ウィンドウ(1 つだけ)と、その中のタブ
//
// 前はウィンドウを機能ごとに 8 つ出していたが、画面に散らばって邪魔なので 1 つにまとめた。
// 画面の左に縦長に置き、上のタブで中身を切り替える。位置と大きさはドラッグで変えられる。
// =============================================================================
void GameDebugUI::BeginPanel()
{
	const ImGuiIO& io = ImGui::GetIO();
	// 左上の部屋の名前・目標の表示と重ならないよう、その下から画面の下の近くまで
	ImGui::SetNextWindowPos(ImVec2(10.0f, 125.0f), ImGuiCond_FirstUseEver);
	ImGui::SetNextWindowSize(ImVec2(440.0f, (std::max)(io.DisplaySize.y - 140.0f, 300.0f)), ImGuiCond_FirstUseEver);
	const bool visible = ImGui::Begin(u8"デバッグ###DebugPanel");
	// ウィンドウが折りたたまれているときは、タブの並びも開かない(Begin を呼んだら End は必ず呼ぶ)
	m_PanelOpen = visible && ImGui::BeginTabBar("##DebugTabs", ImGuiTabBarFlags_FittingPolicyScroll);
}

void GameDebugUI::EndPanel()
{
	if (m_PanelOpen)
	{
		ImGui::EndTabBar();
	}
	ImGui::End();
	m_PanelOpen = false;
}

bool GameDebugUI::BeginTab(const char* label)
{
	return m_PanelOpen && ImGui::BeginTabItem(label);
}

void GameDebugUI::EndTab()
{
	ImGui::EndTabItem();
}

// ステージのタブ: ゲームの状態、部屋のカメラ、鍵、部屋へのワープ
int GameDebugUI::DrawStage(const Stage& stage, const StageInfo& info, ThirdPersonCamera::Settings& camera)
{
	int warp = -1;
	if (BeginTab(u8"ステージ"))
	{
		const auto& shots = stage.GetShots();
		ImGui::Text(u8"ゲームの状態: %s", info.stateName);
		ImGui::Text(u8"カメラ: %d %s", info.shotIndex,
			(info.shotIndex >= 0 && info.shotIndex < static_cast<int>(shots.size()))
				? shots[info.shotIndex].roomName : "");
		ImGui::Text(u8"カメラ切り替え: %d 回  入力の引き継ぎ: %s",
			info.cutCount, info.basisHeld ? u8"中" : u8"なし");
		ImGui::Text(u8"鍵: 倉庫 %s / 礼拝堂 %s / 出口 %s",
			(info.keys & (1u << Stage::KeyStorage)) ? u8"あり" : u8"なし",
			(info.keys & (1u << Stage::KeyChapel)) ? u8"あり" : u8"なし",
			(info.keys & (1u << Stage::KeyExit)) ? u8"あり" : u8"なし");

		// 部屋の真ん中へワープ(1〜9 キーでも同じ。10 番目からはボタンだけ)
		ImGui::TextUnformatted(u8"ワープ(1 から 9 キー):");
		for (int i = 0; i < static_cast<int>(shots.size()); ++i)
		{
			char label[64];
			std::snprintf(label, sizeof(label), "%d %s", i + 1, shots[i].roomName);
			if (i % 3 != 0)
			{
				ImGui::SameLine();
			}
			if (ImGui::Button(label))
			{
				warp = i;
			}
		}

		// 三人称カメラの調整(マウスでスライダーを触るときは、Tab でカーソルを出す)
		if (ImGui::CollapsingHeader(u8"三人称カメラ###ThirdPerson", ImGuiTreeNodeFlags_DefaultOpen))
		{
			ImGui::TextUnformatted(u8"Tab: マウスカーソルを出す / 戻す");
			ImGui::Checkbox(u8"固定カメラにする", &m_PlayerView.fixedCameras);
			ImGui::SliderFloat(u8"距離", &camera.distance, 1.0f, 8.0f);
			ImGui::SliderFloat(u8"肩へずらす量", &camera.shoulderOffset, 0.0f, 1.0f);
			ImGui::SliderFloat(u8"マウス感度", &camera.mouseSensitivity, 0.0005f, 0.01f, "%.4f");
			ImGui::SliderFloat(u8"スティックで回る速さ", &camera.stickSpeed, 0.5f, 6.0f);
			ImGui::Checkbox(u8"自動でプレイヤーの後ろへ戻る", &camera.autoFollow);
			ImGui::SliderFloat(u8"戻り始めるまでの秒数", &camera.autoFollowDelay, 0.0f, 5.0f);
			ImGui::SliderFloat(u8"戻る速さ", &camera.autoFollowRate, 0.1f, 6.0f);
			ImGui::SliderFloat(u8"壁から離す距離", &camera.wallMargin, 0.0f, 0.8f);
			ImGui::SliderFloat(u8"クイックターンで回り込む速さ", &camera.swingRate, 1.0f, 20.0f);
			ImGui::SliderFloat(u8"構えたときの距離", &camera.aimDistance, 0.3f, 3.0f);
			ImGui::SliderFloat(u8"構えたときに肩へずらす量", &camera.aimShoulderOffset, 0.0f, 1.0f);
			ImGui::SliderFloat(u8"構えたときの視点の速さ", &camera.aimSensitivityScale, 0.2f, 1.0f);
			ImGui::SliderFloat(u8"構える・戻すときのカメラの速さ", &camera.aimBlendRate, 1.0f, 30.0f);
			ImGui::SliderFloat(u8"撃ったときの視点の反動の速さ", &camera.kickFrequency, 1.0f, 10.0f);
			ImGui::SliderFloat(u8"視点の反動の収まりやすさ", &camera.kickDamping, 0.05f, 0.95f);
			ImGui::SliderFloat(u8"視点の左右のぶれ(跳ね上がりに対して)", &camera.kickSideShare, 0.0f, 1.0f);
		}
		EndTab();
	}
	return warp;
}

// 光と影のタブ: 部屋の明るさ・懐中電灯の形・影・光の筋を、遊びながら調整する
void GameDebugUI::DrawLightEffects(VolumetricLight::Settings& settings, FlashlightShadow::Settings& shadow,
	StageLights::Settings& lamps, DustMotes::Settings& dust)
{
	if (BeginTab(u8"光と影"))
	{
		DrawLightingSettings();

		ImGui::SeparatorText(u8"影");
		ImGui::Checkbox(u8"影を出す", &shadow.enabled);
		// しま模様の影(シャドウアクネ)が出たら大きく、影が物から浮いて見えたら小さくする
		ImGui::SliderFloat(u8"面からずらす距離(m)", &shadow.normalOffset, 0.0f, 0.15f);
		ImGui::SliderFloat(u8"影を調べる距離(m)", &shadow.farPlane, 2.0f, 80.0f);
		// PCSS: 物に近い影はくっきり、物から離れるほどぼける
		ImGui::Checkbox(u8"影のぼけを距離で変える(PCSS)", &shadow.pcss);
		ImGui::SliderFloat(u8"ライトの大きさ", &shadow.lightSize, 0.0005f, 0.03f, "%.4f");
		ImGui::SliderFloat(u8"ぼかしの上限(ピクセル)", &shadow.maxRadiusTexels, 1.0f, 32.0f);

		ImGui::SeparatorText(u8"光の筋");
		ImGui::Checkbox(u8"光の筋を出す", &settings.enabled);
		// 上げると筋がはっきりし、部屋全体がほこりっぽくもやっとする
		ImGui::SliderFloat(u8"空気の濃さ", &settings.density, 0.0f, 2.0f);
		ImGui::SliderFloat(u8"明るさ", &settings.intensity, 0.0f, 1.5f);
		// 大きいほど、ライトの方を見たときだけ明るく、横から見ると淡くなる
		ImGui::SliderFloat(u8"前方散乱", &settings.forwardScatter, 0.0f, 0.95f);
		// 大きいほど、円すいの芯だけが細い筋に見える
		ImGui::SliderFloat(u8"筋の絞り", &settings.beamSharpness, 0.5f, 8.0f);
		ImGui::SliderFloat(u8"弱まる距離(m)", &settings.falloffDistance, 0.5f, 15.0f);
		ImGui::SliderFloat(u8"調べる距離(m)", &settings.maxDistance, 2.0f, 60.0f);
		// 多いほどなめらかで重い
		ImGui::SliderInt(u8"歩数", &settings.steps, 4, 128);
		// 空気の濃さにムラを付けて、ゆっくり流す
		ImGui::SliderFloat(u8"ほこりのムラ", &settings.dustAmount, 0.0f, 1.0f);
		ImGui::SliderFloat(u8"もやの細かさ", &settings.dustScale, 0.1f, 6.0f);
		ImGui::SliderFloat(u8"ほこりの細かさ", &settings.dustDetailScale, 0.5f, 12.0f);
		ImGui::SliderFloat(u8"ほこりの流れる速さ", &settings.dustSpeed, 0.0f, 0.5f);

		// 光の中だけで光る、漂うほこりの粒
		ImGui::SeparatorText(u8"ほこりの粒");
		ImGui::Checkbox(u8"ほこりの粒を出す", &dust.enabled);
		ImGui::SliderInt(u8"粒の数", &dust.count, 0, 600);
		ImGui::SliderFloat(u8"粒の明るさ", &dust.brightness, 0.0f, 2.0f);
		ImGui::SliderFloat(u8"粒の大きさ(小)", &dust.sizeMin, 0.001f, 0.05f, "%.3f");
		ImGui::SliderFloat(u8"粒の大きさ(大)", &dust.sizeMax, 0.001f, 0.05f, "%.3f");
		ImGui::SliderFloat(u8"漂う速さ", &dust.driftSpeed, 0.0f, 0.2f);
		ImGui::SliderFloat(u8"きらめき", &dust.twinkle, 0.0f, 1.0f);

		// 廊下・倉庫・食堂・礼拝堂のランタンと、出口ホールのシャンデリア。明かりの下は敵からも見つかりやすくなる
		ImGui::SeparatorText(u8"ステージの明かり");
		ImGui::Checkbox(u8"明かりを点ける", &lamps.enabled);
		ImGui::SliderFloat(u8"ランタンの明るさ", &lamps.lanternIntensity, 0.0f, 4.0f);
		ImGui::SliderFloat(u8"ランタンの届く距離(m)", &lamps.lanternRange, 1.0f, 12.0f);
		ImGui::SliderFloat(u8"シャンデリアの明るさ", &lamps.chandelierIntensity, 0.0f, 4.0f);
		ImGui::SliderFloat(u8"シャンデリアの届く距離(m)", &lamps.chandelierRange, 1.0f, 15.0f);
		ImGui::SliderFloat(u8"揺らぎ・ちらつき", &lamps.flicker, 0.0f, 2.0f);
		// 大きくすると、光が壁を越えて隣の部屋の床に漏れる
		ImGui::SliderFloat(u8"部屋の外で消える幅(m)", &lamps.fadeWidth, 0.0f, 1.0f);
		EndTab();
	}
}

// 持ち物のタブ: 腕の形と、手に持つ小物の位置を遊びながら調整する。
// 値はキャラクターから見た向き(x = 右、y = 上、z = 前)、単位は cm。
void GameDebugUI::DrawHeldItems(PlayerAnimator::Settings& settings, Gun& gun)
{
	if (BeginTab(u8"持ち物"))
	{
		ImGui::TextUnformatted(u8"Q: 銃を出す / しまう  F: ペンライトを出す / しまう(暗い所では自動)  Tab: カーソルを出す");
		ImGui::TextUnformatted(u8"右クリック / LT: 構える  左クリック / RT: 撃つ  R / X: リロード");
		// showAim: ライトは光の向きを手首の形から決めるので、向きの欄を出さない
		auto drawArm = [](const char* id, PlayerAnimator::ArmPose& arm, bool showAim)
		{
			ImGui::PushID(id);
			ImGui::DragFloat3(u8"手首の位置(肩から)", &arm.hand.x, 0.5f, -80.0f, 80.0f);
			ImGui::DragFloat3(u8"ひじを向ける方向", &arm.pole.x, 0.05f, -2.0f, 2.0f);
			if (showAim)
			{
				ImGui::DragFloat3(u8"小物を向ける方向", &arm.aim.x, 0.02f, -2.0f, 2.0f);
			}
			ImGui::DragFloat3(u8"小物の位置のずれ", &arm.itemOffset.x, 0.2f, -30.0f, 30.0f);
			ImGui::PopID();
		};
		if (ImGui::CollapsingHeader(u8"ペンライトを持つ左腕", ImGuiTreeNodeFlags_DefaultOpen))
		{
			drawArm("Flashlight", settings.flashlight, false);
		}
		if (ImGui::CollapsingHeader(u8"ペンライトを持って走るとき", ImGuiTreeNodeFlags_DefaultOpen))
		{
			drawArm("FlashlightRun", settings.flashlightRun, false);
			ImGui::SliderFloat(u8"左右に向けられる角度(走る)", &settings.runAimYawLimitDeg, 0.0f, 90.0f);
		}
		// アニメーションの左腕の振りを、ペンライトを持つ腕にどれだけ残すか(0 = 止めたまま)
		ImGui::SliderFloat(u8"腕の振りを残す割合(歩く)", &settings.lightSwingWalk, 0.0f, 1.0f);
		ImGui::SliderFloat(u8"腕の振りを残す割合(走る)", &settings.lightSwingRun, 0.0f, 1.0f);
		ImGui::Checkbox(u8"ペンライトを持っている間は銃を片手で持つ(構えたら両手)", &settings.gunOneHandedWithLight);
		if (ImGui::CollapsingHeader(u8"銃を片手で持つとき", ImGuiTreeNodeFlags_DefaultOpen))
		{
			drawArm("GunOneHand", settings.gunOneHand, true);
			ImGui::SliderFloat(u8"腕の振りを残す割合(銃・片手で歩く)", &settings.gunSwingOneHand, 0.0f, 1.0f);
		}
		if (ImGui::CollapsingHeader(u8"銃を両手で持つとき"))
		{
			drawArm("Gun", settings.gun, true);
		}
		if (ImGui::CollapsingHeader(u8"銃を持って走るとき", ImGuiTreeNodeFlags_DefaultOpen))
		{
			drawArm("GunRun", settings.gunRun, true);
			ImGui::Checkbox(u8"走るときは片手で持つ(左手を離して振る)", &settings.gunRunOneHanded);
		}
		ImGui::DragFloat3(u8"しゃがむとき銃を持つ手をずらす(止まっているとき)", &settings.gunCrouchOffset.x, 0.5f, -40.0f, 40.0f);
		ImGui::DragFloat3(u8"しゃがむとき銃を持つ手をずらす(歩くとき)", &settings.gunCrouchWalkOffset.x, 0.5f, -40.0f, 40.0f);
		ImGui::DragFloat3(u8"しゃがむとき左ひじを向ける方向", &settings.gunCrouchLeftPole.x, 0.05f, -2.0f, 2.0f);
		ImGui::DragFloat3(u8"しゃがんで歩くとき左ひじを向ける方向", &settings.gunCrouchWalkLeftPole.x, 0.05f, -2.0f, 2.0f);
		ImGui::DragFloat3(u8"しゃがんで歩くとき右ひじを向ける方向(銃)", &settings.gunCrouchWalkPole.x, 0.05f, -2.0f, 2.0f);
		ImGui::DragFloat3(u8"しゃがんで歩くときの銃口の向き", &settings.gunCrouchWalkAim.x, 0.02f, -1.0f, 1.0f);
		ImGui::DragFloat3(u8"しゃがんで歩くとき左ひじを向ける方向(ペンライト)", &settings.flashlightCrouchWalkPole.x, 0.05f, -2.0f, 2.0f);
		ImGui::DragFloat3(u8"しゃがむときライトを持つ手をずらす(止まっているとき)", &settings.flashlightCrouchOffset.x, 0.5f, -40.0f, 40.0f);
		ImGui::DragFloat3(u8"しゃがむときライトを持つ手をずらす(歩くとき)", &settings.flashlightCrouchWalkOffset.x, 0.5f, -40.0f, 40.0f);
		// 構えていないときの両手持ち: 左手を、お手本の両手持ちと同じ所で銃に添える
		ImGui::Checkbox(u8"銃に左手を添える(ペンライトを握ったこぶしを右手の下へ)", &settings.gunTwoHanded);
		ImGui::DragFloat3(u8"左ひじを向ける方向", &settings.gunLeftPole.x, 0.05f, -2.0f, 2.0f);
		// 銃を持つとき、ペンライトを握った左のこぶしを右手の下に添える(ライトは銃身と同じ向き)
		ImGui::DragFloat3(u8"銃の下のペンライトの位置(銃の右・上・前)", &settings.gunLightOffset.x, 0.2f, -20.0f, 20.0f);
		ImGui::SliderFloat(u8"ペンライトを銃身のまわりに回す(度)", &settings.gunLightRollDeg, -180.0f, 180.0f);
		// 構えているとき: 左腕を右手首の下へ交差させる持ち方
		ImGui::DragFloat3(u8"構え: 銃の下のペンライトの位置(銃の右・上・前)", &settings.aimLightOffset.x, 0.2f, -20.0f, 20.0f);
		ImGui::SliderFloat(u8"構え: ペンライトを銃身のまわりに回す(度)", &settings.aimLightRollDeg, -180.0f, 180.0f);
		ImGui::DragFloat3(u8"構え: 左ひじの向き", &settings.aimLeftPole.x, 0.05f, -1.0f, 1.0f);
		ImGui::SliderFloat(u8"腕の振りを残す割合(銃・歩く)", &settings.gunSwingWalk, 0.0f, 1.0f);
		ImGui::SliderFloat(u8"腕の振りを残す割合(銃・走る)", &settings.gunSwingRun, 0.0f, 1.0f);
		ImGui::SliderFloat(u8"持ち替えで腕が動く速さ", &settings.armBlendRate, 1.0f, 30.0f);
		// 握る形: オフにすると、指が開いたまま・手首の向きもアニメーションのまま(比べる用)
		ImGui::Checkbox(u8"握る(指を曲げ、手首を小物に合わせる)", &settings.grip);
		ImGui::SliderFloat(u8"ねじれを前腕で受け持つ割合", &settings.forearmTwistShare, 0.0f, 1.0f);
		// ライトの握り方と手首の形。光の向きはここから決まる(変えると、照らす向きも変わる)
		if (ImGui::CollapsingHeader(u8"ライトを握る手首の形", ImGuiTreeNodeFlags_DefaultOpen))
		{
			ImGui::SliderFloat(u8"ライトを斜めに握る角度(度)", &settings.flashlightGripTiltDeg, -45.0f, 45.0f);
			ImGui::SliderFloat(u8"前腕のひねり(+ = 手のひらを下へ)", &settings.lightWristRollDeg, -60.0f, 90.0f);
			ImGui::SliderFloat(u8"手首を小指側へ曲げる(度)", &settings.lightWristUlnarDeg, -20.0f, 40.0f);
			ImGui::SliderFloat(u8"手首を手のひら側へ曲げる(度)", &settings.lightWristFlexDeg, -40.0f, 40.0f);
		}

		// ライトをカメラの見ている所(画面の真ん中)へ向ける
		if (ImGui::CollapsingHeader(u8"ライトをカメラに向ける", ImGuiTreeNodeFlags_DefaultOpen))
		{
			ImGui::Checkbox(u8"カメラの見ている所を照らす", &settings.lightFollowsCamera);
			ImGui::SliderFloat(u8"左右に向けられる角度", &settings.aimYawLimitDeg, 10.0f, 90.0f);
			ImGui::SliderFloat(u8"上に向けられる角度", &settings.aimUpLimitDeg, 0.0f, 80.0f);
			ImGui::SliderFloat(u8"下に向けられる角度", &settings.aimDownLimitDeg, 0.0f, 80.0f);
			// 向けた角度のうち、上半身のひねりで受け持つ割合(残りは腕で回す)
			ImGui::SliderFloat(u8"上半身で受け持つ割合(左右)", &settings.aimSpineYawShare, 0.0f, 1.0f);
			ImGui::SliderFloat(u8"上半身で受け持つ割合(上下)", &settings.aimSpinePitchShare, 0.0f, 1.0f);
			ImGui::SliderFloat(u8"残りを頭で向く割合", &settings.aimHeadShare, 0.0f, 1.0f);
			ImGui::SliderFloat(u8"体ごと向き直る角度", &settings.bodyTurnStartDeg, 0.0f, 90.0f);
			ImGui::SliderFloat(u8"体が向き直る速さ", &settings.bodyTurnRate, 1.0f, 20.0f);
			// カメラを急に振ると、ライトが少し遅れてすっと追いつく
			ImGui::SliderFloat(u8"ライトがついてくる速さ", &settings.lightSpringStiffness, 4.0f, 40.0f);
			// 手ぶれ(度): 止まっている〜走っているの間で変わり、敵が近いほど足される
			ImGui::SliderFloat(u8"手ぶれ(止まっている)", &settings.tremorIdleDeg, 0.0f, 2.0f);
			ImGui::SliderFloat(u8"手ぶれ(走っている)", &settings.tremorRunDeg, 0.0f, 5.0f);
			ImGui::SliderFloat(u8"手ぶれ(敵が近い)", &settings.tremorFearDeg, 0.0f, 5.0f);
			ImGui::SliderFloat(u8"手ぶれの速さ", &settings.tremorSpeed, 0.1f, 4.0f);
		}

		// 銃を構える(右クリック / LT)。腕は構えのアニメーションのまま、上半身で銃口を向ける
		if (ImGui::CollapsingHeader(u8"銃を構える", ImGuiTreeNodeFlags_DefaultOpen))
		{
			ImGui::SliderFloat(u8"構える・下ろす速さ", &settings.gunAimBlendRate, 1.0f, 30.0f);
			ImGui::Checkbox(u8"銃口を画面の真ん中へ向ける", &settings.gunAimAtTarget);
			ImGui::SliderFloat(u8"左右に向けられる角度##Gun", &settings.gunAimYawLimitDeg, 0.0f, 60.0f);
			ImGui::SliderFloat(u8"上に向けられる角度##Gun", &settings.gunAimUpLimitDeg, 0.0f, 80.0f);
			ImGui::SliderFloat(u8"下に向けられる角度##Gun", &settings.gunAimDownLimitDeg, 0.0f, 80.0f);
			ImGui::SliderFloat(u8"銃口を照準へ合わせ続ける速さ", &settings.gunAimTrackRate, 1.0f, 60.0f);
			ImGui::SliderFloat(u8"向き直るときの足の踏み替えの半径(m)", &settings.aimStepRadius, 0.0f, 0.5f);
			ImGui::SliderFloat(u8"踏み替えるときの最低の足の速さ", &settings.aimStepMinSpeed, 0.0f, 1.5f);
		}

		// 撃つ(左クリック / RT)。弾・狙いの絞り・当たったとき・銃声・演出
		if (ImGui::CollapsingHeader(u8"撃つ", ImGuiTreeNodeFlags_DefaultOpen))
		{
			Gun::Settings& edit = gun.GetSettings();
			ImGui::Text(u8"弾: %d / %d%s  絞り %.2f  散らばり %.2f 度",
				gun.GetMagazine(), gun.GetReserve(), gun.IsReloading() ? u8"(リロード中)" : "",
				gun.GetFocus(), gun.GetSpreadRadians() * 57.2958f);
			if (ImGui::Button(u8"予備の弾を 9 発足す")) { gun.AddReserve(edit.magazineSize); }
			ImGui::SameLine();
			ImGui::Checkbox(u8"弾が減らない", &edit.infiniteAmmo);
			ImGui::SliderInt(u8"マガジンの弾の数", &edit.magazineSize, 1, 30);
			ImGui::SliderFloat(u8"撃つ間隔(秒)", &edit.fireInterval, 0.05f, 1.5f);
			ImGui::SliderFloat(u8"リロードの時間(秒)", &edit.reloadTime, 0.2f, 5.0f);
			ImGui::SliderFloat(u8"撃てる構えの度合い", &edit.minAimWeight, 0.0f, 1.0f);
			ImGui::SeparatorText(u8"狙いの絞り");
			ImGui::SliderFloat(u8"一番広い散らばり(度)", &edit.spreadMaxDeg, 0.0f, 10.0f);
			ImGui::SliderFloat(u8"絞りきった散らばり(度)", &edit.spreadMinDeg, 0.0f, 5.0f);
			ImGui::SliderFloat(u8"絞りきるまでの時間(秒)", &edit.focusTime, 0.1f, 5.0f);
			ImGui::SliderFloat(u8"歩きながらの絞りの上限", &edit.movingFocusMax, 0.0f, 1.0f);
			ImGui::SliderFloat(u8"1 発で戻る絞り", &edit.shotFocusLoss, 0.0f, 1.0f);
			ImGui::SeparatorText(u8"当たったとき");
			ImGui::SliderFloat(u8"弾が届く距離", &edit.range, 5.0f, 100.0f);
			ImGui::SliderInt(u8"体のダメージ", &edit.bodyDamage, 0, 10);
			ImGui::SliderInt(u8"頭のダメージ", &edit.headDamage, 0, 10);
			ImGui::SliderFloat(u8"頭とみなす高さ(てっぺんから)", &edit.headSize, 0.05f, 0.8f);
			ImGui::SeparatorText(u8"銃声(敵に聞こえる)");
			ImGui::SliderFloat(u8"聞こえる距離", &edit.noiseRadius, 0.0f, 60.0f);
			ImGui::SliderFloat(u8"近くで聞いたときの警戒度", &edit.noiseStrength, 0.0f, 2.0f);
			ImGui::SliderFloat(u8"壁越しの倍率", &edit.noiseWallFactor, 0.0f, 1.0f);
			ImGui::SeparatorText(u8"演出");
			ImGui::DragFloat3(u8"銃口の位置(握る所から、cm)", &edit.muzzleOffset.x, 0.2f, -30.0f, 40.0f);
			ImGui::SliderFloat(u8"銃口の光の時間(秒)", &edit.flashDuration, 0.0f, 0.3f);
			ImGui::SliderFloat(u8"銃口の光の届く距離", &edit.flashRange, 0.0f, 20.0f);
			ImGui::SliderFloat(u8"銃口の光の明るさ", &edit.flashIntensity, 0.0f, 10.0f);
			ImGui::SliderFloat(u8"カメラの跳ね上がり(度)", &edit.recoilCameraDeg, 0.0f, 6.0f);
			ImGui::SliderFloat(u8"銃口の跳ね上がり(度)", &settings.recoilGunFlipDeg, 0.0f, 40.0f);
			ImGui::SliderFloat(u8"銃が手前へ下がる距離(cm)", &settings.recoilKickBack, 0.0f, 15.0f);
			ImGui::SliderFloat(u8"銃口の左右のぶれ(度)", &settings.recoilSideDeg, 0.0f, 10.0f);
			ImGui::SliderFloat(u8"上半身の反り(度)", &settings.recoilSpineDeg, 0.0f, 20.0f);
			ImGui::SliderFloat(u8"頭を動かさない割合", &settings.recoilHeadSteady, 0.0f, 1.0f);
			ImGui::SliderFloat(u8"反動の速さ(1 秒に揺れる回数)", &settings.recoilFrequency, 1.0f, 10.0f);
			ImGui::SliderFloat(u8"反動の収まりやすさ", &settings.recoilDamping, 0.05f, 0.95f);
		}

		// リロード(R / X)の動き。時刻はリロードの進み(0〜1)で、音もこの時刻に鳴る
		if (ImGui::CollapsingHeader(u8"リロードの動き"))
		{
			ImGui::Checkbox(u8"リロードの動きを付ける", &settings.reloadMotion);
			ImGui::DragFloat3(u8"胸から見た銃の位置(右・上・前)", &settings.reloadGunOffset.x, 0.5f, -60.0f, 60.0f);
			ImGui::SliderFloat(u8"銃口を上へ(度)", &settings.reloadGunPitchDeg, -30.0f, 60.0f);
			ImGui::SliderFloat(u8"銃の上を右へ倒す(度)", &settings.reloadGunRollDeg, -60.0f, 60.0f);
			ImGui::SliderFloat(u8"銃口を左右へ(度、- = 内側)", &settings.reloadGunYawDeg, -45.0f, 45.0f);
			ImGui::DragFloat3(u8"腰から見たマガジン入れの位置", &settings.reloadPouch.x, 0.5f, -40.0f, 40.0f);
			ImGui::SliderFloat(u8"マガジンを差す向きの傾き(度)", &settings.reloadMagTiltDeg, -30.0f, 40.0f);
			ImGui::SliderFloat(u8"差し込む前に構える距離(cm)", &settings.reloadInsertDistance, 0.0f, 20.0f);
			ImGui::DragFloat3(u8"スライドをつかむ位置(銃の座標)", &settings.reloadSlideGrab.x, 0.2f, -20.0f, 20.0f);
			ImGui::SliderFloat(u8"スライドを引く距離(cm)", &settings.reloadRackDistance, 0.0f, 12.0f);
			ImGui::SliderFloat(u8"銃を見るために頭を下げる(度)", &settings.reloadHeadPitchDeg, 0.0f, 40.0f);
			ImGui::SliderFloat(u8"銃の方へ頭を向ける(度)", &settings.reloadHeadYawDeg, -30.0f, 30.0f);
			ImGui::SliderFloat(u8"上半身をかがめる(度)", &settings.reloadSpinePitchDeg, 0.0f, 20.0f);
			ImGui::SliderFloat(u8"マガジンを落とすとき銃を払う(度)", &settings.reloadFlickDeg, 0.0f, 40.0f);
			ImGui::SliderFloat(u8"押し込んだとき銃が跳ねる(cm)", &settings.reloadSlapLift, 0.0f, 5.0f);
			ImGui::SliderFloat(u8"押し込んだとき銃口が跳ねる(度)", &settings.reloadSlapPitchDeg, 0.0f, 15.0f);
			ImGui::SliderFloat(u8"押し込む手が行き過ぎる(cm)", &settings.reloadSlapOvershoot, 0.0f, 3.0f);
			ImGui::SliderFloat(u8"スライドを離したとき銃が前へ出る(cm)", &settings.reloadRackKick, 0.0f, 5.0f);
			ImGui::SliderFloat(u8"スライドを離したとき銃口が下がる(度)", &settings.reloadRackDipDeg, 0.0f, 15.0f);
			ImGui::SliderFloat(u8"手応えの長さ", &settings.reloadImpactLength, 0.02f, 0.2f);
			ImGui::Checkbox(u8"マガジンを指で握る", &settings.reloadMagFingers);
			ImGui::SliderFloat(u8"古いマガジンが落ちる時刻", &settings.reloadDropAt, 0.0f, 0.3f);
			ImGui::SliderFloat(u8"新しいマガジンをつかむ時刻", &settings.reloadGrabAt, 0.2f, 0.6f);
			ImGui::SliderFloat(u8"マガジンが差さる時刻", &settings.reloadInsertAt, 0.4f, 0.8f);
			ImGui::SliderFloat(u8"スライドを引ききる時刻(空から)", &settings.reloadRackAt, 0.6f, 0.95f);
		}
		EndTab();
	}
}

// 音のタブ: 音量と足音の調整、1 つずつ鳴らして確かめる
void GameDebugUI::DrawSound(SoundEffects& sound, PlayerAnimator::Settings& animation)
{
	if (BeginTab(u8"音"))
	{
		if (!sound.IsReady())
		{
			ImGui::TextColored(ImVec4(1.0f, 0.5f, 0.4f, 1.0f), u8"音を鳴らせません(音の出る機器がない、など)");
		}
		SoundEffects::Settings& edit = sound.GetSettings();
		ImGui::SliderFloat(u8"全体の音量", &edit.masterVolume, 0.0f, 1.0f);

		if (ImGui::CollapsingHeader(u8"足音", ImGuiTreeNodeFlags_DefaultOpen))
		{
			ImGui::SliderFloat(u8"歩き", &edit.walkStepVolume, 0.0f, 1.0f);
			ImGui::SliderFloat(u8"走り", &edit.runStepVolume, 0.0f, 1.0f);
			ImGui::SliderFloat(u8"しゃがみ", &edit.crouchStepVolume, 0.0f, 1.0f);
			ImGui::SliderFloat(u8"構えて歩く", &edit.aimStepVolume, 0.0f, 1.0f);
			ImGui::SliderFloat(u8"高さのばらつき", &edit.stepPitchVariation, 0.0f, 0.3f);
			ImGui::SliderFloat(u8"床がきしむ確率", &edit.creakChance, 0.0f, 1.0f);
			// 足首がどれだけ上がって・下りたら 1 歩とみなすか(アニメーションから足音を見つける)
			ImGui::SliderFloat(u8"足を上げたとみなす高さ(cm)", &animation.footLiftHeight, 1.0f, 20.0f);
			ImGui::SliderFloat(u8"床に着いたとみなす高さ(cm)", &animation.footContactHeight, 0.5f, 10.0f);
		}

		if (ImGui::CollapsingHeader(u8"鳴らしてみる", ImGuiTreeNodeFlags_DefaultOpen))
		{
			ImGui::TextUnformatted(u8"assets/sound/<名前>.wav を置くと、起動したときにその音に差し替わる");
			for (int i = 0; i < static_cast<int>(SoundEffects::Id::Count); ++i)
			{
				const SoundEffects::Id id = static_cast<SoundEffects::Id>(i);
				ImGui::PushID(i);
				if (ImGui::Button(u8"鳴らす"))
				{
					sound.Play(id);
				}
				ImGui::SameLine();
				ImGui::Text(u8"%s  %s.wav  %.2f 秒  %s", SoundEffects::GetLabel(id), SoundEffects::GetFileName(id),
					sound.GetDuration(id), sound.IsFromFile(id) ? u8"(WAV)" : u8"(合成)");
				ImGui::PopID();
			}
		}
		EndTab();
	}
}

// 敵のタブ。
// 上から「今の状態」→「見えているもの(知覚)」→「状態遷移の履歴」→「調整用の数値」の順。
void GameDebugUI::DrawEnemy(const std::vector<Enemy*>& enemies, const WaypointGraph& waypoints)
{
	if (enemies.empty())
	{
		return;
	}
	if (BeginTab(u8"敵"))
	{
		// ---- どの敵を見るか(下の表示と調整は、選んだ敵だけが対象) ----
		m_SelectedEnemy = (std::clamp)(m_SelectedEnemy, 0, static_cast<int>(enemies.size()) - 1);
		for (int i = 0; i < static_cast<int>(enemies.size()); ++i)
		{
			char label[64];
			std::snprintf(label, sizeof(label), u8"%d 体目: %s##EnemySelect", i + 1,
				StateLabel(enemies[i]->GetState()));
			if (i > 0)
			{
				ImGui::SameLine();
			}
			if (ImGui::RadioButton(label, m_SelectedEnemy == i))
			{
				m_SelectedEnemy = i;
			}
		}
		ImGui::Checkbox(u8"線は選んだ敵だけ描く", &m_EnemyView.selectedOnly);
		ImGui::SameLine();
		ImGui::TextDisabled(u8"F2: 選んだ敵をプレイヤーの前に呼ぶ(AI を止めた的になる)");
		ImGui::Separator();
		Enemy& enemy = *enemies[m_SelectedEnemy];

		// ---- 今の状態と警戒度 ----
		ImGui::Text(u8"状態: %s(%.1f 秒)  移動: %s",
			StateLabel(enemy.GetState()),
			enemy.GetStateTime(),
			MoveStatusLabel(enemy.GetMoveStatus()));

		const Enemy::Settings& settings = enemy.GetSettings();
		char suspicionText[64];
		std::snprintf(suspicionText, sizeof(suspicionText), u8"警戒度 %.2f", enemy.GetSuspicion());
		ImGui::ProgressBar(enemy.GetSuspicion(), ImVec2(-1.0f, 0.0f), suspicionText);
		ImGui::Text(u8"しきい値: 警戒 %.2f / 調査 %.2f / 追跡 1.00",
			settings.alertThreshold, settings.investigateThreshold);
		ImGui::Text(u8"最後に見てから: %.1f 秒  捕まえた回数: %d%s",
			(std::min)(enemy.GetTimeSinceSeen(), 999.0f),
			enemy.GetCatchCount(),
			enemy.IsTouchingPlayer() ? u8"(接触中)" : "");
		ImGui::Text(u8"体力: %d / %d", enemy.GetHealth(), settings.maxHealth);

		// ---- 知覚(今フレームの判定結果) ----
		if (ImGui::CollapsingHeader(u8"知覚###Perception", ImGuiTreeNodeFlags_DefaultOpen))
		{
			const EnemyPerception::SightResult& sight = enemy.GetSight();
			ImGui::Text(u8"距離 %.1f  角度 %.0f 度  %s%s",
				sight.distance, sight.angleDeg,
				sight.inCone ? u8"[視界内] " : "",
				sight.inNearSense ? u8"[気配の範囲]" : "");
			ImGui::Text(u8"体: 頭 %s / 胸 %s / ひざ %s",
				SeenLabel(sight.bodyPointVisible[0]),
				SeenLabel(sight.bodyPointVisible[1]),
				SeenLabel(sight.bodyPointVisible[2]));
			ImGui::Text(u8"プレイヤー位置の明るさ %.2f  懐中電灯が見える: %s",
				sight.sceneBrightness, YesNo(sight.flashlightVisible));
			ImGui::Text(u8"明るさ %.2f  ->  見える距離 %.1f",
				sight.brightness, sight.effectiveViewDistance);
			ImGui::Text(u8"見えやすさ %.2f  %s", sight.score,
				sight.bodySeen ? u8"(体が見えた)" : (sight.lightGlimpse ? u8"(光だけ見えた)" : ""));
		}

		// ---- 状態遷移の履歴(新しい順) ----
		if (ImGui::CollapsingHeader(u8"状態遷移の履歴###Transitions", ImGuiTreeNodeFlags_DefaultOpen))
		{
			for (const Enemy::TransitionRecord& record : enemy.GetTransitionLog())
			{
				ImGui::Text(u8"%6.1f 秒  %s -> %s : %s", record.time,
					StateLabel(record.from),
					StateLabel(record.to),
					record.reason.c_str());
			}
			if (enemy.GetTransitionLog().empty())
			{
				ImGui::TextUnformatted(u8"(まだありません)");
			}
		}

		// ---- デバッグ操作 ----
		bool aiEnabled = enemy.IsAIEnabled();
		if (ImGui::Checkbox(u8"AI を動かす", &aiEnabled))
		{
			enemy.SetAIEnabled(aiEnabled);
		}
		ImGui::SameLine();
		if (ImGui::Button(u8"初期位置に戻す##Enemy")) { enemy.Respawn(); }
		if (ImGui::Button(u8"巡回させる")) { enemy.ForceState(Enemy::State::Patrol, u8"デバッグボタン"); }
		ImGui::SameLine();
		if (ImGui::Button(u8"プレイヤーを調査させる")) { enemy.ForceState(Enemy::State::Investigate, u8"デバッグボタン"); }
		ImGui::SameLine();
		if (ImGui::Button(u8"追跡させる")) { enemy.ForceState(Enemy::State::Chase, u8"デバッグボタン"); }

		// ---- 調整用の数値 ----
		if (ImGui::CollapsingHeader(u8"知覚の調整###Perception settings"))
		{
			EnemyPerception::Settings& perception = enemy.GetPerceptionSettings();
			ImGui::SliderFloat(u8"見える最大距離", &perception.viewDistance, 2.0f, 30.0f);
			ImGui::SliderFloat(u8"視界の半分の角度", &perception.viewHalfAngleDeg, 10.0f, 85.0f);
			ImGui::SliderFloat(u8"気配で気づく距離", &perception.nearSenseDistance, 0.0f, 5.0f);
			ImGui::SliderFloat(u8"十分明るいとみなす明るさ", &perception.fullBrightness, 0.1f, 2.0f);
			ImGui::SliderFloat(u8"暗いときの見える距離の倍率", &perception.darkViewScale, 0.1f, 1.0f);
			ImGui::SliderFloat(u8"暗いときの見えやすさの下限", &perception.darkVisibility, 0.0f, 1.0f);
			ImGui::SliderFloat(u8"懐中電灯の目立ちやすさ", &perception.beaconBrightness, 0.0f, 1.0f);
			ImGui::SliderFloat(u8"照らされたときのまぶしさ", &perception.beaconInBeamBrightness, 0.0f, 2.0f);
			ImGui::SliderFloat(u8"光だけ見えたときの見えやすさ", &perception.lightGlimpseScore, 0.0f, 1.0f);
			ImGui::SliderFloat(u8"しゃがみの倍率", &perception.crouchFactor, 0.0f, 1.0f);
			ImGui::SliderFloat(u8"止まっているときの倍率", &perception.idleFactor, 0.0f, 1.0f);
			ImGui::SliderFloat(u8"走っているときの倍率", &perception.runFactor, 1.0f, 3.0f);
		}

		if (ImGui::CollapsingHeader(u8"警戒度の調整###Suspicion settings"))
		{
			Enemy::Settings& edit = enemy.GetSettings();
			ImGui::SliderFloat(u8"上がる速さ", &edit.suspicionGain, 0.1f, 5.0f);
			ImGui::SliderFloat(u8"下がる速さ", &edit.suspicionDecay, 0.0f, 1.0f);
			ImGui::SliderFloat(u8"警戒のしきい値", &edit.alertThreshold, 0.05f, edit.investigateThreshold - 0.05f);
			ImGui::SliderFloat(u8"調査のしきい値", &edit.investigateThreshold, edit.alertThreshold + 0.05f, 0.95f);
			ImGui::SliderFloat(u8"光だけのときの上限", &edit.lightOnlyCap, 0.0f, 1.0f);
			ImGui::SliderFloat(u8"調査で見回す時間", &edit.lookAroundTime, 0.5f, 10.0f);
			ImGui::SliderFloat(u8"見失った後に探す時間", &edit.searchTime, 0.5f, 15.0f);
			ImGui::SliderFloat(u8"見失うまでの時間", &edit.loseSightTime, 0.2f, 6.0f);
		}

		if (ImGui::CollapsingHeader(u8"撃たれたときの調整###Hit settings"))
		{
			Enemy::Settings& edit = enemy.GetSettings();
			ImGui::SliderInt(u8"体力", &edit.maxHealth, 1, 20);
			ImGui::SliderFloat(u8"ひるむ時間", &edit.staggerTime, 0.0f, 2.0f);
			ImGui::SliderFloat(u8"頭に当たったときの倍率", &edit.headStaggerScale, 1.0f, 3.0f);
			ImGui::SliderFloat(u8"のけぞる角度", &edit.staggerLeanDeg, 0.0f, 45.0f);
			ImGui::SliderFloat(u8"押される速さ", &edit.knockbackSpeed, 0.0f, 8.0f);
			ImGui::SliderFloat(u8"倒れきるまでの時間", &edit.fallTime, 0.1f, 2.0f);
			ImGui::SliderFloat(u8"起き上がるまでの時間(0 で起きない)", &edit.downTime, 0.0f, 60.0f);
			ImGui::SliderFloat(u8"起き上がるのにかかる時間", &edit.getUpTime, 0.2f, 5.0f);
		}

		if (ImGui::CollapsingHeader(u8"移動の調整###Movement##Enemy"))
		{
			Enemy::Settings& edit = enemy.GetSettings();
			ImGui::SliderFloat(u8"巡回の速さ", &edit.walkSpeed, 0.5f, 8.0f);
			ImGui::SliderFloat(u8"調査の速さ", &edit.investigateSpeed, 0.5f, 8.0f);
			ImGui::SliderFloat(u8"探すときの速さ", &edit.searchSpeed, 0.5f, 8.0f);
			ImGui::SliderFloat(u8"追跡の速さ", &edit.chaseSpeed, 0.5f, 10.0f);
			ImGui::SliderFloat(u8"加速##Enemy", &edit.acceleration, 1.0f, 40.0f);
			ImGui::SliderFloat(u8"向きを変える速さ##Enemy", &edit.turnSpeed, 1.0f, 30.0f);
			ImGui::SliderFloat(u8"経路を探し直す間隔", &edit.repathInterval, 0.1f, 3.0f);
			ImGui::SliderFloat(u8"巡回地点で止まる時間", &edit.patrolWait, 0.0f, 5.0f);
			ImGui::Text(u8"経路: %d / %d 点目、残り %.2f(A* が調べた地点 %d / %d)",
				static_cast<int>(enemy.GetPathIndex()),
				static_cast<int>(enemy.GetPath().size()),
				enemy.GetRemainingPathLength(),
				waypoints.GetLastExpandedCount(),
				static_cast<int>(waypoints.GetNodes().size()));
		}

		if (ImGui::CollapsingHeader(u8"表示###View##Enemy", ImGuiTreeNodeFlags_DefaultOpen))
		{
			ImGui::Checkbox(u8"視界", &m_EnemyView.showVision);
			ImGui::SameLine();
			ImGui::Checkbox(u8"経路", &m_EnemyView.showPath);
			ImGui::SameLine();
			ImGui::Checkbox(u8"ウェイポイント", &m_EnemyView.showWaypoints);
		}
		EndTab();
	}
}

// プレイヤーのタブ: 今の状態と、移動の数値・表示の切り替え
void GameDebugUI::DrawPlayer(Player& player, const RaycastHit* forwardHit, PlayerAnimator::Settings& animation)
{
	if (BeginTab(u8"プレイヤー"))
	{
		ImGui::TextUnformatted(u8"WASD / 矢印: 移動  Shift: 走る  C: しゃがむ  F: 懐中電灯");

		const auto& position = player.GetTransform().position;
		ImGui::Text(u8"状態: %s", PlayerStateLabel(player.GetMoveState()));
		ImGui::Text(u8"位置: %.2f, %.2f, %.2f", position.x, position.y, position.z);
		ImGui::Text(u8"速さ: %.2f  高さ: %.2f",
			player.GetHorizontalSpeed(), player.GetCurrentHeight());
		ImGui::Text(u8"接地: %s  頭上が塞がっている: %s",
			YesNo(player.IsGrounded()),
			YesNo(player.IsStandBlocked()));
		ImGui::Text(u8"懐中電灯: %s", player.IsFlashlightOn() ? u8"点灯" : u8"消灯");
		if (forwardHit != nullptr)
		{
			ImGui::Text(u8"正面のレイ: 箱 %d に %.2f で当たった",
				forwardHit->boxIndex, forwardHit->distance);
		}
		else
		{
			ImGui::TextUnformatted(u8"正面のレイ: 何もない");
		}

		if (ImGui::Button(u8"初期位置に戻す##Player"))
		{
			player.Respawn();
		}

		if (ImGui::CollapsingHeader(u8"移動の調整###Movement"))
		{
			Player::Settings& settings = player.GetSettings();
			ImGui::SliderFloat(u8"歩く速さ", &settings.walkSpeed, 0.5f, 10.0f);
			ImGui::SliderFloat(u8"走る速さ", &settings.runSpeed, 0.5f, 15.0f);
			ImGui::SliderFloat(u8"しゃがみ歩きの速さ", &settings.crouchSpeed, 0.2f, 5.0f);
			ImGui::SliderFloat(u8"重力", &settings.gravity, 1.0f, 60.0f);
			ImGui::SliderFloat(u8"半径", &settings.radius, 0.1f, 1.0f);
			ImGui::SliderFloat(u8"立っているときの高さ", &settings.standHeight,
				settings.crouchHeight + 0.1f, 3.0f);
			ImGui::SliderFloat(u8"しゃがんだときの高さ", &settings.crouchHeight,
				settings.radius * 2.0f, settings.standHeight - 0.1f);
		}

		// 動き出し・止まり・向きの変え方(体の重さ)と、その場の旋回・クイックターン
		if (ImGui::CollapsingHeader(u8"動きの重さ###Weight", ImGuiTreeNodeFlags_DefaultOpen))
		{
			Player::Settings& settings = player.GetSettings();
			ImGui::SliderFloat(u8"動き出しの速さ", &settings.acceleration, 1.0f, 40.0f);
			ImGui::SliderFloat(u8"止まる速さ", &settings.deceleration, 1.0f, 40.0f);
			ImGui::SliderFloat(u8"向きを変える速さ##Player", &settings.turnSpeed, 1.0f, 30.0f);
			ImGui::SliderFloat(u8"1 秒に回れる角度(歩き)", &settings.maxTurnSpeedWalkDeg, 45.0f, 1080.0f, "%.0f");
			ImGui::SliderFloat(u8"1 秒に回れる角度(走り)", &settings.maxTurnSpeedRunDeg, 45.0f, 1080.0f, "%.0f");
			ImGui::Checkbox(u8"体の正面へ進む(横滑りしない)", &settings.moveAlongFacing);
			ImGui::Separator();
			ImGui::Checkbox(u8"その場で足を踏み替えて向き直る", &settings.turnInPlace);
			ImGui::Checkbox(u8"移動の入力でも踏み替えてから歩き出す", &settings.turnInPlaceOnMove);
			ImGui::SliderFloat(u8"踏み替える角度", &settings.turnInPlaceMinDeg, 20.0f, 170.0f, "%.0f");
			ImGui::SliderFloat(u8"旋回の再生速度", &settings.turnInPlaceRate, 0.5f, 3.0f);
			ImGui::SliderFloat(u8"歩き出しへつなぐ残りの角度", &settings.turnExitDeg, 0.0f, 90.0f, "%.0f");
			ImGui::Separator();
			ImGui::Checkbox(u8"クイックターン(後ろ + 走る)", &settings.quickTurn);
			ImGui::SliderFloat(u8"「後ろ」とみなす角度", &settings.quickTurnMinDeg, 90.0f, 180.0f, "%.0f");
			ImGui::SliderFloat(u8"クイックターンの再生速度", &settings.quickTurnRate, 0.5f, 3.0f);
			ImGui::SliderFloat(u8"旋回を始めるまでの猶予(秒)", &settings.turnInputBuffer, 0.0f, 0.3f);
			ImGui::Separator();
			ImGui::SliderFloat(u8"構えたまま前へ歩く速さ", &settings.aimWalkSpeed, 0.3f, 4.0f);
			ImGui::SliderFloat(u8"構えたまま横へ歩く速さ", &settings.aimWalkSpeedSide, 0.3f, 4.0f);
			ImGui::SliderFloat(u8"構えたまま後ろへ歩く速さ", &settings.aimWalkSpeedBack, 0.3f, 4.0f);
			ImGui::SliderFloat(u8"走りながら構えたときのブレーキ", &settings.aimBrake, 5.0f, 60.0f);
			ImGui::SliderFloat(u8"構えて歩くとき体がカメラへ向く速さ", &settings.aimTurnRate, 1.0f, 40.0f);
			ImGui::Checkbox(u8"構えて立ち止まっている間は足を動かさない", &settings.aimPlantFeet);
			ImGui::SliderFloat(u8"足を動かさずに狙える角度", &settings.aimHoldDeg, 0.0f, 60.0f, "%.0f");
			ImGui::SliderFloat(u8"踏み替えて向き直る速さ", &settings.aimStepTurnRate, 1.0f, 30.0f);
			ImGui::SliderFloat(u8"踏み替えて向き直る角度の上限(度/秒)", &settings.aimStepMaxTurnSpeedDeg, 60.0f, 900.0f, "%.0f");
			ImGui::SliderFloat(u8"向き直りをやめる残りの角度", &settings.aimStepDoneDeg, 0.5f, 15.0f);
			const Player::TurnState& turn = player.GetTurn();
			const char* turnName = turn.kind == Player::TurnKind::Left ? u8"左へ旋回"
				: turn.kind == Player::TurnKind::Right ? u8"右へ旋回"
				: turn.kind == Player::TurnKind::Quick ? u8"クイックターン"
				: u8"なし";
			ImGui::Text(u8"旋回: %s  速さ: %.2f m/s  構え: %s", turnName, player.GetHorizontalSpeed(),
				player.IsAiming() ? u8"構えている" : u8"なし");
		}

		// 銃の出し入れ(Q)の動き: 空いた右手で右太もものホルスターから銃を抜く(しまうはその逆)。
		// 時刻は「出す」向きの進み(0 = しまっている、1 = 手に持っている)
		if (ImGui::CollapsingHeader(u8"銃の出し入れの動き###Swap"))
		{
			Player::Settings& settings = player.GetSettings();
			ImGui::Text(u8"出し入れの進み: %.2f%s", player.GetSwapPosition(), player.IsSwapping() ? u8"(出し入れ中)" : "");
			ImGui::Checkbox(u8"出し入れの動きを付ける", &animation.swapMotion);
			ImGui::SliderFloat(u8"出し入れにかかる時間(秒)", &settings.swapSeconds, 0.2f, 3.0f);
			ImGui::SliderFloat(u8"銃をホルスターから抜く時刻", &settings.swapGunAt, 0.1f, 0.9f);
			ImGui::SliderFloat(u8"左手を添え始める時刻", &animation.swapSupportStart, 0.5f, 1.0f);
			ImGui::SliderFloat(u8"銃をホルスターから手へ移す長さ", &animation.swapDrawSlide, 0.0f, 0.3f);
			ImGui::DragFloat3(u8"右の太ももから見たホルスターの位置(右・上・前)", &animation.holsterOffset.x, 0.5f, -40.0f, 40.0f);
			ImGui::DragFloat3(u8"ホルスターの銃口の向き", &animation.holsterAim.x, 0.02f, -1.0f, 1.0f);
			ImGui::DragFloat3(u8"ホルスターの銃の上の向き", &animation.holsterUp.x, 0.02f, -1.0f, 1.0f);
			ImGui::DragFloat3(u8"太ももへ手を下ろすときの右ひじの向き", &animation.swapHolsterPole.x, 0.05f, -2.0f, 2.0f);
			ImGui::DragFloat3(u8"太ももへ手を伸ばすときふくらませる(右・上・前 cm)", &animation.swapReachBulge.x, 0.5f, -30.0f, 30.0f);
			ImGui::DragFloat3(u8"抜いた銃を構えへ運ぶときふくらませる(右・上・前 cm)", &animation.swapDrawBulge.x, 0.5f, -30.0f, 30.0f);
			ImGui::SliderFloat(u8"ホルスターから真上へ引き抜く長さ(cm)", &animation.swapDrawPull, 0.0f, 30.0f);
			ImGui::SliderFloat(u8"引き抜きに使う割合", &animation.swapDrawPullShare, 0.05f, 0.9f);
			ImGui::DragFloat3(u8"構えへ運ぶ途中の銃口の向き", &animation.swapDrawMidAim.x, 0.02f, -1.0f, 1.0f);
			ImGui::DragFloat3(u8"構えへ運ぶ途中の銃の上の向き", &animation.swapDrawMidUp.x, 0.02f, -1.0f, 1.0f);
		}

		// ペンライトを胸のポーチから出す・しまう(F で手動、部屋の明るさで自動)。
		// 進み 0 = ポーチの中、1 = 左手に持っている
		if (ImGui::CollapsingHeader(u8"ペンライトの出し入れ###LightSwap", ImGuiTreeNodeFlags_DefaultOpen))
		{
			Player::Settings& settings = player.GetSettings();
			ImGui::Text(u8"部屋の明るさ: %.3f  ペンライト: %s  進み: %.2f%s", player.GetRoomBrightness(),
				player.IsLightOut() ? u8"出す" : u8"しまう", player.GetLightPosition(),
				player.IsLightSwapping() ? u8"(出し入れ中)" : "");
			ImGui::Checkbox(u8"明るさで自動で出す・しまう", &settings.autoLight);
			ImGui::SliderFloat(u8"これより暗いと出す", &settings.lightDarkBelow, 0.0f, 1.0f);
			ImGui::SliderFloat(u8"これより明るいとしまう", &settings.lightBrightAbove, 0.0f, 1.0f);
			ImGui::SliderFloat(u8"暗くなってから出すまで(秒)", &settings.lightDrawDelay, 0.0f, 2.0f);
			ImGui::SliderFloat(u8"明るい所でしまうまで(秒)", &settings.lightStowDelay, 0.0f, 10.0f);
			ImGui::SliderFloat(u8"出し入れにかかる時間(秒)###LightSwapSeconds", &settings.lightSwapSeconds, 0.2f, 2.0f);
			ImGui::SliderFloat(u8"ポーチから抜く時刻", &settings.lightAttachAt, 0.1f, 0.9f);
			ImGui::SliderFloat(u8"点ける時刻", &settings.lightOnAt, 0.5f, 1.0f);
			ImGui::DragFloat3(u8"胸から見たポーチの位置(右・上・前)", &animation.lightPouchOffset.x, 0.5f, -40.0f, 40.0f);
			ImGui::DragFloat3(u8"ポーチのペンライトのレンズの向き", &animation.lightPouchAim.x, 0.02f, -1.0f, 1.0f);
			ImGui::DragFloat3(u8"ポーチのペンライトの上の向き(握る指の向き)", &animation.lightPouchUp.x, 0.02f, -1.0f, 1.0f);
			ImGui::DragFloat3(u8"ポーチへ手を伸ばすときの左ひじの向き", &animation.lightPouchPole.x, 0.05f, -2.0f, 2.0f);
			ImGui::SliderFloat(u8"しまっているとき銃に添える左手を回す(度)", &animation.gunLeftGripTurnDeg, -180.0f, 180.0f);
			ImGui::DragFloat3(u8"しまっているとき銃に添える左手のずれ(銃の右・上・前)", &animation.gunLeftGripOffset.x, 0.2f, -20.0f, 20.0f);
		}

		// 歩き・走りの姿勢(アニメーションの上から背骨を傾ける)
		if (ImGui::CollapsingHeader(u8"歩き・走りの姿勢###Posture", ImGuiTreeNodeFlags_DefaultOpen))
		{
			ImGui::Checkbox(u8"姿勢を足す", &animation.posture);
			ImGui::SliderFloat(u8"前傾(立って止まっている、度)", &animation.idleLeanDeg, 0.0f, 25.0f);
			ImGui::SliderFloat(u8"前傾(歩く、度)", &animation.walkLeanDeg, 0.0f, 25.0f);
			ImGui::SliderFloat(u8"前傾(走る、度)", &animation.runLeanDeg, 0.0f, 30.0f);
			ImGui::SliderFloat(u8"銃を持つときに足す前傾(度)", &animation.gunLeanDeg, 0.0f, 20.0f);
			ImGui::SliderFloat(u8"動き出し・止まりで傾く(度 / 加速度)", &animation.accelLeanPerMps2, 0.0f, 3.0f);
			ImGui::SliderFloat(u8"動き出し・止まりで傾く上限(度)", &animation.accelLeanMaxDeg, 0.0f, 20.0f);
			ImGui::SliderFloat(u8"頭を起こして前を見る割合", &animation.headLevelShare, 0.0f, 1.0f);
			ImGui::SliderFloat(u8"曲がるとき内側へ傾く(度 / 加速度)", &animation.turnBankPerMps2, 0.0f, 3.0f);
			ImGui::SliderFloat(u8"曲がるとき傾く上限(度)", &animation.turnBankMaxDeg, 0.0f, 20.0f);
			ImGui::SliderFloat(u8"傾きが変わる速さ", &animation.postureRate, 1.0f, 20.0f);
			ImGui::SeparatorText(u8"しゃがみ(丸まった背中を起こし、前を見る)");
			ImGui::SliderFloat(u8"背中を起こす(止まっているとき、度)", &animation.crouchUprightDeg, 0.0f, 60.0f);
			ImGui::SliderFloat(u8"背中を起こす(歩くとき、度。- で前へ倒す)", &animation.crouchWalkUprightDeg, -30.0f, 40.0f);
			ImGui::SliderFloat(u8"顔を上げる(止まっているとき、度)", &animation.crouchHeadUpDeg, 0.0f, 40.0f);
			ImGui::SliderFloat(u8"顔を上げる(歩くとき、度)", &animation.crouchWalkHeadUpDeg, 0.0f, 40.0f);
			ImGui::SliderFloat(u8"腰を落とす(止まっているとき、cm。- で上げる)", &animation.crouchHipDrop, -30.0f, 25.0f);
			ImGui::SliderFloat(u8"腰を落とす(歩くとき、cm)", &animation.crouchWalkHipDrop, 0.0f, 25.0f);
			ImGui::SliderFloat(u8"空いた右腕を体へ引き寄せる割合", &animation.crouchRightArmWeight, 0.0f, 1.0f);
			ImGui::DragFloat3(u8"右の手首の位置(肩から、止まっているとき)", &animation.crouchRightArm.hand.x, 0.5f, -80.0f, 80.0f);
			ImGui::DragFloat3(u8"右の手首の位置(肩から、歩くとき)", &animation.crouchWalkRightHand.x, 0.5f, -80.0f, 80.0f);
			ImGui::DragFloat3(u8"右のひじを向ける方向", &animation.crouchRightArm.pole.x, 0.05f, -2.0f, 2.0f);
			ImGui::SliderFloat(u8"空いた右手を握る(0 = パーのまま、1 = 銃を握る形)", &animation.crouchRightHandCurl, 0.0f, 1.2f);
			ImGui::SeparatorText(u8"しゃがんで止まっているときの脚");
			ImGui::SliderFloat(u8"ひざを正面へ向ける割合", &animation.crouchKneeForward, 0.0f, 1.0f);
			ImGui::DragFloat3(u8"左の足首を動かす(cm)", &animation.crouchFootOffset[0].x, 0.5f, -40.0f, 40.0f);
			ImGui::DragFloat3(u8"右の足首を動かす(cm)", &animation.crouchFootOffset[1].x, 0.5f, -40.0f, 40.0f);
			ImGui::SliderFloat(u8"左のつま先を下げる(度)", &animation.crouchFootPitchDeg[0], -30.0f, 80.0f);
			ImGui::SliderFloat(u8"右のつま先を下げる(度)", &animation.crouchFootPitchDeg[1], -30.0f, 80.0f);
			ImGui::SeparatorText(u8"しゃがみ歩きの足運び");
			ImGui::SliderFloat(u8"腰の上下の揺れを残す割合", &animation.crouchWalkBobKeep, 0.0f, 1.0f);
			ImGui::SliderFloat(u8"腰の高さを平均する速さ", &animation.crouchWalkBobRate, 0.5f, 8.0f);
			ImGui::SliderFloat(u8"歩幅の割合", &animation.crouchWalkStride, 0.4f, 1.2f);
			ImGui::SliderFloat(u8"ひざを正面へ向ける割合(歩くとき)", &animation.crouchWalkKneeForward, 0.0f, 1.0f);
			ImGui::DragFloat3(u8"左の足首を動かす(歩くとき、cm)", &animation.crouchWalkFootOffset[0].x, 0.5f, -30.0f, 30.0f);
			ImGui::DragFloat3(u8"右の足首を動かす(歩くとき、cm)", &animation.crouchWalkFootOffset[1].x, 0.5f, -30.0f, 30.0f);
			ImGui::SeparatorText(u8"しゃがむ動き");
			ImGui::Checkbox(u8"しゃがむアニメーションを流す", &animation.crouchDownMotion);
			ImGui::SliderFloat(u8"しゃがむ速さ", &animation.crouchDownRate, 0.5f, 2.5f);
			ImGui::SliderFloat(u8"しゃがむアニメーションへ混ぜる時間(秒)", &animation.crouchDownFadeIn, 0.0f, 0.5f);
			ImGui::SliderFloat(u8"しゃがみの待機へ混ぜる時間(秒)", &animation.crouchDownFadeOut, 0.05f, 1.0f);
			ImGui::SeparatorText(u8"立ち上がり");
			ImGui::Checkbox(u8"立ち上がる動きを足す", &animation.standUpMotion);
			ImGui::SliderFloat(u8"前へ倒す(度)", &animation.standUpLeanDeg, 0.0f, 40.0f);
			ImGui::SliderFloat(u8"前へ倒す時間(秒)", &animation.standUpLeanTime, 0.05f, 1.0f);
			ImGui::SliderFloat(u8"後ろへ揺り戻す(度)", &animation.standUpSettleDeg, 0.0f, 15.0f);
			ImGui::SliderFloat(u8"揺り戻す時間(秒)", &animation.standUpSettleTime, 0.05f, 1.0f);
			ImGui::SliderFloat(u8"ひざで受け止める深さ(cm)", &animation.standUpDip, 0.0f, 15.0f);
			ImGui::SliderFloat(u8"頭を起こしておく割合", &animation.standUpHeadShare, 0.0f, 1.0f);
			ImGui::SliderFloat(u8"立つ形へ混ぜる時間(秒)", &animation.standUpFadeSeconds, 0.05f, 1.0f);
		}

		if (ImGui::CollapsingHeader(u8"表示###View", ImGuiTreeNodeFlags_DefaultOpen))
		{
			ImGui::Checkbox(u8"上から見下ろすデバッグカメラ", &m_PlayerView.followCamera);
			ImGui::SliderFloat(u8"カメラの距離", &m_PlayerView.cameraDistance, 2.0f, 30.0f);
			ImGui::SliderFloat(u8"カメラの高さ", &m_PlayerView.cameraHeight, 0.5f, 20.0f);
			ImGui::Checkbox(u8"当たり判定の箱", &m_PlayerView.showColliders);
			ImGui::Checkbox(u8"正面のレイ", &m_PlayerView.showForwardRay);
		}
		EndTab();
	}
}

// カメラのタブ(手動で置く)と、形状のタブ(デバッグ用の線の形を試す)
void GameDebugUI::Draw()
{
	if (BeginTab(u8"カメラ"))
	{
		ImGui::Checkbox(u8"カメラを手動で動かす", &m_CameraSettings.editPose);

		if (m_CameraSettings.editPose)
		{
			ImGui::DragFloat3(u8"位置##Camera", m_CameraSettings.position, 0.1f);
			ImGui::DragFloat3(u8"注視点", m_CameraSettings.target, 0.1f);
		}
		EndTab();
	}

	if (BeginTab(u8"形状"))
	{
		ImGui::Checkbox(u8"表示する", &m_DebugDraw.enabled);

		ImGui::TextUnformatted(u8"球");
		ImGui::DragFloat3(u8"位置##Sphere", &m_DebugDraw.spherePosition.x, 0.1f);
		ImGui::DragFloat(u8"半径##Sphere", &m_DebugDraw.sphereRadius, 0.1f, 0.01f, 20.0f);

		ImGui::TextUnformatted(u8"コーン");
		ImGui::DragFloat3(u8"頂点##Cone", &m_DebugDraw.coneApex.x, 0.1f);
		ImGui::DragFloat3(u8"向き##Cone", &m_DebugDraw.coneDirection.x, 0.1f);
		ImGui::DragFloat(u8"高さ##Cone", &m_DebugDraw.coneHeight, 0.1f, 0.01f, 30.0f);
		ImGui::DragFloat(u8"半径##Cone", &m_DebugDraw.coneRadius, 0.1f, 0.01f, 20.0f);

		ImGui::TextUnformatted(u8"カプセル");
		ImGui::DragFloat3(u8"始点##Capsule", &m_DebugDraw.capsuleStart.x, 0.1f);
		ImGui::DragFloat3(u8"終点##Capsule", &m_DebugDraw.capsuleEnd.x, 0.1f);
		ImGui::DragFloat(u8"半径##Capsule", &m_DebugDraw.capsuleRadius, 0.1f, 0.01f, 20.0f);
		EndTab();
	}
}

// 「光と影」タブの最初に出す、部屋の明るさと懐中電灯の設定(Game::UpdateLighting がこの値を使う)
void GameDebugUI::DrawLightingSettings()
{
	if (ImGui::CollapsingHeader(u8"明るさと懐中電灯###Lighting", ImGuiTreeNodeFlags_DefaultOpen))
	{
		ImGui::DragFloat3(u8"平行光の向き", m_Lighting.direction, 0.005f);
		ImGui::ColorEdit3(u8"平行光の色", m_Lighting.color);
		ImGui::SliderFloat(u8"環境光", &m_Lighting.ambient, 0.0f, 0.5f);
		ImGui::Separator();
		ImGui::DragFloat3(u8"懐中電灯の位置", m_Lighting.flashPosition, 0.1f);
		ImGui::DragFloat3(u8"懐中電灯の向き", m_Lighting.flashDirection, 0.01f);
		ImGui::SliderFloat(u8"懐中電灯の届く距離", &m_Lighting.flashRange, 1.0f, 100.0f);
		ImGui::SliderFloat(
			u8"内側の角度",
			&m_Lighting.flashInnerAngleDeg,
			1.0f,
			m_Lighting.flashOuterAngleDeg - 1.0f);

		ImGui::SliderFloat(
			u8"外側の角度",
			&m_Lighting.flashOuterAngleDeg,
			m_Lighting.flashInnerAngleDeg + 1.0f,
			89.0f);

		ImGui::Checkbox(u8"プレイヤーが持つ", &m_Lighting.flashHeldByPlayer);
		ImGui::Checkbox(u8"カメラに付ける", &m_Lighting.flashFollowCamera);
		ImGui::Checkbox(u8"懐中電灯を使う", &m_Lighting.flashEnabled);

		// 光は距離の 2 乗で弱まる: 近くの壁は明るく、廊下の奥は闇に沈む
		ImGui::SeparatorText(u8"懐中電灯の明るさ");
		ImGui::ColorEdit3(u8"ライトの色", m_Lighting.flashTint);
		ImGui::SliderFloat(u8"ライトの強さ", &m_Lighting.flashIntensity, 0.5f, 20.0f);
		ImGui::SliderFloat(u8"光が半分になる距離(m)", &m_Lighting.flashHalfDistance, 0.5f, 10.0f);

		// 真ん中の明るい芯・反射板の輪・外へうすく広がる光(内側の角度は使わない)
		ImGui::SeparatorText(u8"光の模様");
		ImGui::SliderFloat(u8"芯の大きさ", &m_Lighting.flashCore, 0.05f, 0.8f);
		ImGui::SliderFloat(u8"輪の位置", &m_Lighting.flashRingAt, 0.1f, 0.95f);
		ImGui::SliderFloat(u8"輪の太さ", &m_Lighting.flashRingWidth, 0.01f, 0.3f);
		ImGui::SliderFloat(u8"輪の明るさ", &m_Lighting.flashRingStrength, 0.0f, 1.0f);
		ImGui::SliderFloat(u8"うすい広がり", &m_Lighting.flashSpill, 0.0f, 0.6f);
		ImGui::SliderFloat(u8"ムラ", &m_Lighting.flashWobble, 0.0f, 0.3f);

		// 壁で跳ね返った光が、照らしていない床や自分の体をうっすら照らす(敵の明るさの判定にも入る)
		ImGui::SeparatorText(u8"跳ね返り");
		ImGui::Checkbox(u8"跳ね返りを出す", &m_Lighting.bounceEnabled);
		ImGui::SliderFloat(u8"跳ね返りの強さ", &m_Lighting.bounceStrength, 0.0f, 0.3f);
		ImGui::ColorEdit3(u8"壁の色", m_Lighting.bounceTint);
		ImGui::SliderFloat(u8"跳ね返す壁までの距離(m)", &m_Lighting.bounceReach, 1.0f, 15.0f);
		ImGui::SliderFloat(u8"跳ね返りの届く距離(m)", &m_Lighting.bounceRange, 0.5f, 8.0f);
		ImGui::SliderFloat(u8"壁から離す距離(m)", &m_Lighting.bounceWallOffset, 0.05f, 1.0f);

		// 床や家具のつや。斜めから見るほど強く光る(Fresnel)
		ImGui::SeparatorText(u8"つや");
		ImGui::SliderFloat(u8"つやの鋭さ", &m_Lighting.specularShininess, 2.0f, 256.0f, "%.0f", ImGuiSliderFlags_Logarithmic);
		ImGui::SliderFloat(u8"つやの強さ", &m_Lighting.specularStrength, 0.0f, 6.0f);

		// 明るい部屋から暗い廊下へ出ると、最初は暗く、少しずつ目が慣れる
		ImGui::SeparatorText(u8"露出(目の慣れ)");
		ImGui::Checkbox(u8"自動で合わせる", &m_Lighting.autoExposure);
		ImGui::SliderFloat(u8"露出(自動でないとき)", &m_Lighting.exposure, 0.1f, 3.0f);
		ImGui::SliderFloat(u8"目指す明るさ", &m_Lighting.exposureKey, 0.05f, 1.0f);
		ImGui::SliderFloat(u8"慣れる度合い", &m_Lighting.exposureAdapt, 0.0f, 1.0f);
		ImGui::SliderFloat(u8"露出の下限", &m_Lighting.exposureMin, 0.1f, 1.5f);
		ImGui::SliderFloat(u8"露出の上限", &m_Lighting.exposureMax, 0.5f, 4.0f);
		ImGui::SliderFloat(u8"明るさに慣れる速さ", &m_Lighting.exposureDownSpeed, 0.1f, 10.0f);
		ImGui::SliderFloat(u8"暗さに慣れる速さ", &m_Lighting.exposureUpSpeed, 0.05f, 5.0f);
	}
}
