#pragma once
#include "Camera.h"
#include "DebugDraw.h"
#include "GameDebugUI.h"
#include "Scene.h"
#include "SceneLighting.h"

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

public:
	Game(); // コンストラクタ
	~Game(); // デストラクタ

	void Init(); // 初期化
	void Update(); // 更新
	void Draw(); // 描画
	void Uninit(); // 終了処理
};
