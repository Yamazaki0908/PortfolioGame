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

	// ステージの当たり判定、プレイヤー、デバッグ画面に出す「正面のレイ」
	static constexpr float kForwardRayLength = 20.0f; // 正面のレイの長さ
	CollisionWorld m_Collision;
	Player* m_Player = nullptr;
	StaticModel* m_Tower = nullptr; // 塔のモデル(読み込んだ後に大きさから当たり判定を作る)
	RaycastHit m_ForwardHit;
	bool m_ForwardRayHit = false;

	// 敵が道を探すためのウェイポイント。地点はコンストラクタで置き、リンク(つながり)は
	// 塔を含めたすべての当たり判定がそろった Init で作る。
	static constexpr float kWaypointLinkDistance = 7.5f;
	WaypointGraph m_Waypoints;
	Enemy* m_Enemy = nullptr;

	void BuildTestLevel();     // テスト用の部屋を作る
	void UpdateFollowCamera(); // プレイヤーの後ろを追いかけるカメラ(仮)
	void UpdateLighting();     // ImGui の値とプレイヤーの懐中電灯からライトを決める

public:
	Game(); // コンストラクタ
	~Game(); // デストラクタ

	bool Init(); // 初期化
	void Update(); // 更新
	void Draw(); // 描画
	void Uninit(); // 終了処理
};
