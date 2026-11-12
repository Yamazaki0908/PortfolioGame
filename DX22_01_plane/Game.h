#pragma once
#include "Camera.h"
#include "DebugDraw.h"
#include "GameDebugUI.h"
#include "Scene.h"
#include "SceneLighting.h"
#include "Collision.h"
#include "WaypointGraph.h"

class Enemy;
class Player;
class StaticModel;

class Game
{
private:

	// カメラ
	Camera  m_Camera;

	// 現在のシーンと、その中にあるゲームオブジェクト
	SceneLighting m_Lighting;
	Scene m_Scene;

	// デバッグ描画
	DebugDraw m_DebugDraw;
	GameDebugUI m_DebugUI;
	bool m_ImGuiInitialized = false;

	// Level colliders, the player, and the forward ray shown in the debug UI
	static constexpr float kForwardRayLength = 20.0f;
	CollisionWorld m_Collision;
	Player* m_Player = nullptr;
	StaticModel* m_Tower = nullptr;
	RaycastHit m_ForwardHit;
	bool m_ForwardRayHit = false;

	// Points the enemy finds its way along. Links are built in Init, once
	// every collider (including the tower) is known.
	static constexpr float kWaypointLinkDistance = 7.5f;
	WaypointGraph m_Waypoints;
	Enemy* m_Enemy = nullptr;

	void BuildTestLevel();
	void UpdateFollowCamera();
	void UpdateLighting();

public:
	Game(); // コンストラクタ
	~Game(); // デストラクタ

	bool Init(); // 初期化
	void Update(); // 更新
	void Draw(); // 描画
	void Uninit(); // 終了処理
};
