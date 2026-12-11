#pragma once

#include <string>

struct ImFont;

// =============================================================================
// ゲーム画面の表示(HUD)
//
// ImGui を使って、ゲームの文字を 3D の画面の上に重ねて出す。
//   - タイトル画面 / ゲームオーバー画面 / クリア画面(画面全体を暗くして中央に文字)
//   - 遊んでいる間: 部屋の名前、今の目標、持っている鍵、近くで調べられるものの案内
//   - 一時的なメッセージ(「倉庫の鍵を手に入れた」など。数秒で消える)
//
// 文字はすべて UTF-8(u8"...")。ImGui の標準フォントには日本語がないので、
// GameDebugUI::LoadJapaneseFont で読み込んだフォントが必要。
// =============================================================================
class GameHUD
{
public:
	// 遊んでいる間に出す情報
	struct PlayingInfo
	{
		const char* roomName = "";
		const char* objective = "";
		unsigned int keys = 0;     // 持っている鍵(ビット)
		const char* prompt = "";   // 近くで調べられるもの(空なら出さない)
		float playTime = 0.0f;     // 経過時間(秒)
		bool flashlightOn = true;
		bool holdingGun = false;   // 銃を持っている(ライトは腰で消えている)
		bool chased = false;       // 敵に追われている
		bool showReticle = false;  // 画面の真ん中に小さな印を出す(肩越しのカメラのとき)

		// ---- 銃 ----
		bool aiming = false;          // 構えている(狙いの円を出す)
		float reticleRadius = 0.0f;   // 狙いの円の半径(ピクセル。弾の散らばる範囲)
		float hitMarker = 0.0f;       // 当たったときの印(1 = 当たった瞬間、0 = 消えた)
		int magazine = 0;             // マガジンの弾
		int reserve = 0;              // 予備の弾
		bool reloading = false;
		float reloadProgress = 0.0f;  // 0〜1
	};

	void Update(float deltaTime);
	void ShowMessage(const std::string& text, float seconds);
	void ClearMessage();

	// light: 電球の明るさ(0〜1)、visibility: 文字全体の濃さ、time: 案内を明滅させる時間(秒)
	void DrawTitle(float light, float visibility, float time) const;

	// タイトル画面に大きく出す題名(UTF-8)。題名用のフォントはこの字だけを読み込む
	static constexpr const char* kTitleName = u8"タイトル未定";
	// 題名の文字の高さ(画面の高さに対する割合)
	static constexpr float kTitleHeight = 0.16f;
	// 題名用の大きなフォント(GameDebugUI::LoadDisplayFont で読み込んだもの。nullptr なら普段のフォントを拡大)
	void SetTitleFont(ImFont* font) { m_TitleFont = font; }
	void DrawPlaying(const PlayingInfo& info) const;
	void DrawGameOver(float playTime) const;
	void DrawClear(float playTime) const;

private:
	// 画面全体を暗くして、中央に大きな見出しと説明を出す(タイトル・ゲームオーバー・クリアで共通)
	void DrawCenterScreen(const char* id, const char* heading, const char* const* lines,
		int lineCount, float dim, float headingScale) const;

	std::string m_Message;
	float m_MessageTime = 0.0f; // 残り表示時間
	ImFont* m_TitleFont = nullptr;
};
