#pragma once

#include <SimpleMath.h>
#include <vector>

#include "PlayerAnimator.h"
#include "ThirdPersonCamera.h"
#include "FlashlightShadow.h"
#include "StageLights.h"
#include "VolumetricLight.h"

class Enemy;
class Gun;
class Player;
class SoundEffects;
class Stage;
class WaypointGraph;
struct RaycastHit;
struct ImFont;

// =============================================================================
// デバッグ画面(ImGui)
//
// ImGui の「デバッグ」ウィンドウ(タブで切り替え)を描き、スライダーなどで変えた値を持っておく。
// 値を実際に使う(ライトに反映する、線を描く)のは Game と DebugDraw の役目で、
// このクラスは「画面」と「値の置き場所」だけを受け持つ。
// =============================================================================
class GameDebugUI
{
public:
	// 「形状」タブ: 線で描く図形のお試し表示
	struct DebugDrawSettings
	{
		// テスト用の部屋と重ならないように、最初は表示しない
		bool enabled = false;
		DirectX::SimpleMath::Vector3 spherePosition{ -5.0f, 2.0f, 0.0f };
		float sphereRadius = 2.0f;
		DirectX::SimpleMath::Vector3 coneApex{ 0.0f, 0.0f, 0.0f };
		DirectX::SimpleMath::Vector3 coneDirection{ 0.0f, 1.0f, 0.0f };
		float coneHeight = 4.0f;
		float coneRadius = 2.0f;
		DirectX::SimpleMath::Vector3 capsuleStart{ 5.0f, 1.0f, 0.0f };
		DirectX::SimpleMath::Vector3 capsuleEnd{ 5.0f, 5.0f, 0.0f };
		float capsuleRadius = 1.0f;
	};

	// 「光と影」タブの「明るさと懐中電灯」: Game::UpdateLighting がこの値を SceneLighting に送る。
	// ImGui のスライダーに渡しやすいように、ベクトルは float[3] で持っている。
	struct LightingSettings
	{
		float direction[3] = { 1.0f, -1.0f, 0.0f };         // 平行光の向き
		float color[3] = { 0.12f, 0.12f, 0.12f };           // 平行光の色(暗めにしてホラーの雰囲気)
		float ambient = 0.04f;                              // 環境光(どこでも同じ明るさ)
		float flashPosition[3] = { 0.0f, 6.0f, -10.0f };    // 懐中電灯を固定するときの位置
		float flashDirection[3] = { 0.0f, -0.1f, 1.0f };    // 懐中電灯を固定するときの向き
		float flashRange = 80.0f;                           // 懐中電灯の届く距離
		float flashInnerAngleDeg = 21.565f;                 // ここまではまっすぐ明るい
		float flashOuterAngleDeg = 41.409f;                 // ここに向かって暗くなる
		// 懐中電灯の持ち主: プレイヤーが持つ(優先)> カメラに付ける > 上の位置と向きで固定
		bool flashHeldByPlayer = true;
		bool flashFollowCamera = true;
		bool flashEnabled = true; // デバッグ用の主電源。プレイヤーの F キーとは別
	};

	// 「カメラ」タブ: editPose をオンにすると、追従カメラの代わりにこの位置から見る
	struct CameraSettings
	{
		bool editPose = false;
		float position[3] = { 0.0f, 10.0f, -50.0f };
		float target[3] = { 0.0f, 0.0f, 0.0f };
	};

	// 「プレイヤー」タブの表示設定。普段は三人称カメラを使う。
	// fixedCameras をオンにすると部屋ごとの固定カメラ、followCamera をオンにすると
	// 真上寄りの後ろから見るデバッグ用カメラになる。
	struct PlayerViewSettings
	{
		bool fixedCameras = false;
		bool followCamera = false;
		float cameraDistance = 9.0f;
		float cameraHeight = 6.0f;
		bool showColliders = true;
		bool showForwardRay = true;
	};

	// 「敵」タブの表示設定
	struct EnemyViewSettings
	{
		bool showWaypoints = true;
		bool showPath = true;
		bool showVision = true; // 視界コーン、体へのレイ、警戒度のバー
		bool selectedOnly = false; // 経路と視界の線を、敵タブで選んだ敵だけ描く
	};

	// ImGui に日本語フォントを読み込む。ImGui::CreateContext の後、最初のフレームの前に呼ぶ。
	// 見つからなければ false(ImGui の標準フォントのままになり、日本語は ? で表示される)。
	static bool LoadJapaneseFont(float size);
	// 大きな見出し用のフォント(タイトルの題名など)。text に入っている字だけを size の大きさで読み込むので、
	// 大きくしても文字の画像が小さく済み、拡大したときのようにぼやけない。明朝体があれば明朝体を使う。
	// LoadJapaneseFont の後に呼ぶ(最初に読み込んだフォントが普段の文字に使われる)。読めなければ nullptr
	static ImFont* LoadDisplayFont(const char* text, float size);

	// デバッグ画面は「デバッグ」ウィンドウ 1 つにまとめ、中身をタブで切り替える。
	// BeginPanel と EndPanel の間で下の Draw〜 を呼ぶと、それぞれが 1 つのタブになる(並び = 呼んだ順)。
	void BeginPanel();
	void EndPanel();

	// 「カメラ」と「形状」のタブ
	void Draw();
	// 毎フレーム、ImGui のフレームの中で呼ぶ
	// forwardHit: プレイヤーの正面のレイが何にも当たらなかったときは null
	void DrawPlayer(Player& player, const RaycastHit* forwardHit, PlayerAnimator::Settings& animation);
	// 「敵」タブ。敵が何体いても、タブの上で選んだ 1 体の様子と調整を出す
	void DrawEnemy(const std::vector<Enemy*>& enemies, const WaypointGraph& waypoints);
	int GetSelectedEnemy() const { return m_SelectedEnemy; }

	// 「ステージ」タブに出す、ゲームの今の様子
	struct StageInfo
	{
		const char* stateName = "";  // ゲームの状態(タイトル・プレイ中など)
		int shotIndex = -1;          // 今の部屋のカメラ
		bool basisHeld = false;      // カメラ切り替え前の向きで動いているか(入力の引き継ぎ中)
		int cutCount = 0;            // カメラを切り替えた回数
		unsigned int keys = 0;       // 持っている鍵
	};
	// 「ステージ」タブ。ワープのボタンが押されたら、その部屋の番号を返す(なければ -1)
	// camera: 三人称カメラの調整用の数値(スライダーで変える)
	int DrawStage(const Stage& stage, const StageInfo& info, ThirdPersonCamera::Settings& camera);
	// 「持ち物」タブ: ライトと銃を持つ腕の形・小物の位置をスライダーで調整する。
	// gun: 弾の数・撃つ間隔・狙いの絞り・銃声などの数値
	void DrawHeldItems(PlayerAnimator::Settings& settings, Gun& gun);
	// 「音」タブ: 音量・足音の調整と、1 つずつ鳴らして確かめるボタン
	void DrawSound(SoundEffects& sound, PlayerAnimator::Settings& animation);
	// 「光と影」タブ: 懐中電灯の光の筋(空気の濃さ・明るさなど)と影、ステージの明かりをスライダーで調整する
	void DrawLightEffects(VolumetricLight::Settings& beam, FlashlightShadow::Settings& shadow,
		StageLights::Settings& lamps);

	const DebugDrawSettings& GetDebugDrawSettings() const { return m_DebugDraw; }
	const LightingSettings& GetLightingSettings() const { return m_Lighting; }
	const CameraSettings& GetCameraSettings() const { return m_CameraSettings; }
	const PlayerViewSettings& GetPlayerViewSettings() const { return m_PlayerView; }
	const EnemyViewSettings& GetEnemyViewSettings() const { return m_EnemyView; }

private:
	// タブを 1 つ始める。ウィンドウが閉じている・そのタブが選ばれていないときは false(中身を描かない)
	bool BeginTab(const char* label);
	void EndTab();
	// 平行光・環境光・懐中電灯の角度など(「光と影」タブの中に出す)
	void DrawLightingSettings();

	bool m_PanelOpen = false; // 「デバッグ」ウィンドウとタブの並びが開いているか
	DebugDrawSettings m_DebugDraw;
	LightingSettings m_Lighting;
	CameraSettings m_CameraSettings;
	PlayerViewSettings m_PlayerView;
	EnemyViewSettings m_EnemyView;
	int m_SelectedEnemy = 0; // 「敵」タブで見ている敵の番号
};
