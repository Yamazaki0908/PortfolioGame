#pragma once

#include <SimpleMath.h>

class Enemy;
class Player;
class WaypointGraph;
struct RaycastHit;

// ImGui control values for the current scene. Rendering stays in Game/DebugDraw.
class GameDebugUI
{
public:
	struct DebugDrawSettings
	{
		// Off by default so the sample shapes do not overlap the test level.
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

	struct LightingSettings
	{
		float direction[3] = { 1.0f, -1.0f, 0.0f };
		float color[3] = { 0.12f, 0.12f, 0.12f };
		float ambient = 0.04f;
		float flashPosition[3] = { 0.0f, 6.0f, -10.0f };
		float flashDirection[3] = { 0.0f, -0.1f, 1.0f };
		float flashRange = 80.0f;
		float flashInnerAngleDeg = 21.565f;
		float flashOuterAngleDeg = 41.409f;
		// 懐中電灯の持ち主: プレイヤーが持つ(優先)> カメラに付ける > 上の位置と向きで固定
		bool flashHeldByPlayer = true;
		bool flashFollowCamera = true;
		bool flashEnabled = true; // デバッグ用の主電源。プレイヤーの F キーとは別
	};

	struct CameraSettings
	{
		bool editPose = false;
		float position[3] = { 0.0f, 10.0f, -50.0f };
		float target[3] = { 0.0f, 0.0f, 0.0f };
	};

	struct PlayerViewSettings
	{
		bool followCamera = true;
		float cameraDistance = 9.0f;
		float cameraHeight = 6.0f;
		bool showColliders = true;
		bool showForwardRay = true;
	};

	struct EnemyViewSettings
	{
		bool showWaypoints = true;
		bool showPath = true;
		bool showVision = true; // 視界コーン、体へのレイ、警戒度のバー
	};

	// ImGui に日本語フォントを読み込む。ImGui::CreateContext の後、最初のフレームの前に呼ぶ。
	// 見つからなければ false(ImGui の標準フォントのままになり、日本語は ? で表示される)。
	static bool LoadJapaneseFont(float size);

	void Draw();
	// forwardHit is null when the forward ray hit nothing.
	void DrawPlayer(Player& player, const RaycastHit* forwardHit);
	void DrawEnemy(Enemy& enemy, const WaypointGraph& waypoints);

	const DebugDrawSettings& GetDebugDrawSettings() const { return m_DebugDraw; }
	const LightingSettings& GetLightingSettings() const { return m_Lighting; }
	const CameraSettings& GetCameraSettings() const { return m_CameraSettings; }
	const PlayerViewSettings& GetPlayerViewSettings() const { return m_PlayerView; }
	const EnemyViewSettings& GetEnemyViewSettings() const { return m_EnemyView; }

private:
	DebugDrawSettings m_DebugDraw;
	LightingSettings m_Lighting;
	CameraSettings m_CameraSettings;
	PlayerViewSettings m_PlayerView;
	EnemyViewSettings m_EnemyView;
};
