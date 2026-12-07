#include "GameHUD.h"

#include <cstdio>

#include "Stage.h"
#include "imgui.h"

namespace
{
	// 文字だけを出す、枠も背景もなく、クリックも受け付けないウィンドウの設定
	constexpr ImGuiWindowFlags kOverlayFlags =
		ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoInputs |
		ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoFocusOnAppearing |
		ImGuiWindowFlags_NoNav | ImGuiWindowFlags_AlwaysAutoResize;

	// 秒を「分:秒」の文字にする
	void FormatTime(char* buffer, std::size_t size, float seconds)
	{
		const int total = static_cast<int>(seconds);
		std::snprintf(buffer, size, "%d:%02d", total / 60, total % 60);
	}

	// 1 行を、ウィンドウの横の真ん中にそろえて書く
	void CenteredText(const char* text)
	{
		const float width = ImGui::CalcTextSize(text).x;
		ImGui::SetCursorPosX((ImGui::GetWindowSize().x - width) * 0.5f);
		ImGui::TextUnformatted(text);
	}
}

void GameHUD::Update(float deltaTime)
{
	if (m_MessageTime > 0.0f)
	{
		m_MessageTime -= deltaTime;
	}
}

void GameHUD::ShowMessage(const std::string& text, float seconds)
{
	m_Message = text;
	m_MessageTime = seconds;
}

void GameHUD::ClearMessage()
{
	m_Message.clear();
	m_MessageTime = 0.0f;
}

void GameHUD::DrawCenterScreen(const char* id, const char* heading, const char* const* lines,
	int lineCount, float dim, float headingScale) const
{
	const ImGuiIO& io = ImGui::GetIO();

	// 画面全体を覆う、半透明の黒い背景
	ImGui::SetNextWindowPos(ImVec2(0.0f, 0.0f));
	ImGui::SetNextWindowSize(io.DisplaySize);
	ImGui::SetNextWindowBgAlpha(dim);
	ImGui::Begin(id, nullptr, (kOverlayFlags & ~ImGuiWindowFlags_AlwaysAutoResize) |
		ImGuiWindowFlags_NoBringToFrontOnFocus);

	// 縦の真ん中より少し上から書き始める
	ImGui::SetCursorPosY(io.DisplaySize.y * 0.36f);
	ImGui::SetWindowFontScale(headingScale);
	CenteredText(heading);
	ImGui::SetWindowFontScale(1.2f);
	ImGui::Dummy(ImVec2(0.0f, 24.0f));
	for (int i = 0; i < lineCount; ++i)
	{
		CenteredText(lines[i]);
	}
	ImGui::SetWindowFontScale(1.0f);
	ImGui::End();
}

void GameHUD::DrawTitle() const
{
	const char* lines[] =
	{
		u8"館から脱出せよ。見つかったら逃げろ。",
		"",
		u8"Enter / A ボタン: はじめる",
		"",
		u8"WASD: 移動   マウス: 視点   Shift: 走る",
		u8"C: しゃがむ   F: 懐中電灯   Q: 持ち替え   E: 調べる",
	};
	DrawCenterScreen("##Title", "PortfolioGame", lines, 6, 0.75f, 3.0f);
}

void GameHUD::DrawGameOver(float playTime) const
{
	char time[32];
	FormatTime(time, sizeof(time), playTime);
	char timeLine[64];
	std::snprintf(timeLine, sizeof(timeLine), u8"生き延びた時間  %s", time);
	const char* lines[] =
	{
		timeLine,
		"",
		u8"R / Enter / A ボタン: やり直す",
	};
	DrawCenterScreen("##GameOver", u8"捕まった", lines, 3, 0.8f, 3.0f);
}

void GameHUD::DrawClear(float playTime) const
{
	char time[32];
	FormatTime(time, sizeof(time), playTime);
	char timeLine[64];
	std::snprintf(timeLine, sizeof(timeLine), u8"クリアタイム  %s", time);
	const char* lines[] =
	{
		timeLine,
		"",
		u8"Enter / A ボタン: タイトルへ",
	};
	DrawCenterScreen("##Clear", u8"脱出成功", lines, 3, 0.7f, 3.0f);
}

void GameHUD::DrawPlaying(const PlayingInfo& info) const
{
	const ImGuiIO& io = ImGui::GetIO();

	// ---- 左上: 部屋の名前・目標・持っている鍵 ----
	ImGui::SetNextWindowPos(ImVec2(16.0f, 16.0f));
	ImGui::SetNextWindowBgAlpha(0.35f);
	ImGui::Begin("##Status", nullptr, kOverlayFlags);
	ImGui::SetWindowFontScale(1.2f);
	ImGui::TextUnformatted(info.roomName);
	ImGui::SetWindowFontScale(1.0f);
	ImGui::Text(u8"目標: %s", info.objective);

	std::string keys;
	for (int key = 0; key < Stage::KeyCount; ++key)
	{
		if ((info.keys & (1u << key)) != 0)
		{
			if (!keys.empty())
			{
				keys += u8"、";
			}
			keys += Stage::GetKeyName(key);
		}
	}
	ImGui::Text(u8"持ち物: %s", keys.empty() ? u8"なし" : keys.c_str());
	ImGui::End();

	// ---- 右上: 経過時間・懐中電灯 ----
	char time[32];
	FormatTime(time, sizeof(time), info.playTime);
	ImGui::SetNextWindowPos(ImVec2(io.DisplaySize.x - 16.0f, 16.0f), 0, ImVec2(1.0f, 0.0f));
	ImGui::SetNextWindowBgAlpha(0.35f);
	ImGui::Begin("##Time", nullptr, kOverlayFlags);
	ImGui::Text(u8"時間 %s", time);
	ImGui::Text(u8"持っているもの: %s", info.holdingGun ? u8"拳銃" : u8"懐中電灯");
	ImGui::Text(u8"懐中電灯: %s", info.flashlightOn ? u8"点灯" : u8"消灯");
	ImGui::End();

	// ---- 画面の真ん中: 小さな印(ライトで照らす所・調べる物を狙う目安) ----
	// 一番手前に描く(ウィンドウを作らずに、ImGui の前面の描画リストへ直接描く)
	if (info.showReticle)
	{
		ImDrawList* drawList = ImGui::GetForegroundDrawList();
		const ImVec2 center(io.DisplaySize.x * 0.5f, io.DisplaySize.y * 0.5f);
		drawList->AddCircleFilled(center, 3.5f, IM_COL32(0, 0, 0, 110));     // 明るい所でも見えるように黒い縁
		drawList->AddCircleFilled(center, 2.0f, IM_COL32(235, 235, 235, 170)); // 白い点
	}

	// ---- 上の真ん中: 追われているときの警告 ----
	if (info.chased)
	{
		ImGui::SetNextWindowPos(ImVec2(io.DisplaySize.x * 0.5f, 16.0f), 0, ImVec2(0.5f, 0.0f));
		ImGui::SetNextWindowBgAlpha(0.5f);
		ImGui::Begin("##Chased", nullptr, kOverlayFlags);
		ImGui::SetWindowFontScale(1.4f);
		ImGui::TextColored(ImVec4(1.0f, 0.3f, 0.3f, 1.0f), u8"見つかった。逃げろ");
		ImGui::End();
	}

	// ---- 下の真ん中: 調べられるものの案内と、一時的なメッセージ ----
	const bool hasPrompt = info.prompt != nullptr && info.prompt[0] != '\0';
	const bool hasMessage = m_MessageTime > 0.0f && !m_Message.empty();
	if (hasPrompt || hasMessage)
	{
		ImGui::SetNextWindowPos(ImVec2(io.DisplaySize.x * 0.5f, io.DisplaySize.y - 40.0f), 0, ImVec2(0.5f, 1.0f));
		ImGui::SetNextWindowBgAlpha(0.5f);
		ImGui::Begin("##Prompt", nullptr, kOverlayFlags);
		ImGui::SetWindowFontScale(1.3f);
		if (hasMessage)
		{
			ImGui::TextColored(ImVec4(1.0f, 0.9f, 0.5f, 1.0f), "%s", m_Message.c_str());
		}
		if (hasPrompt)
		{
			ImGui::TextUnformatted(info.prompt);
		}
		ImGui::End();
	}
}
