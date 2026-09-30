#pragma once
#include "Camera.h"
#include "DebugDraw.h"
#include "Scene.h"

class StaticModel;
class Game
{
private:

	// カメラ
	Camera  m_Camera;

	// 現在のシーンと、その中にあるゲームオブジェクト
	Scene m_Scene;
	StaticModel* m_StaticModel = nullptr;

	// デバッグ描画
	DebugDraw m_DebugDraw;
	bool m_ImGuiInitialized = false;

	// デバッグ形状のパラメータ
	bool m_DebugDrawEnabled = true;
	DirectX::SimpleMath::Vector3 m_SpherePosition{ -5.0f, 2.0f, 0.0f };
	float m_SphereRadius = 2.0f;
	DirectX::SimpleMath::Vector3 m_ConeApex{ 0.0f, 0.0f, 0.0f };
	DirectX::SimpleMath::Vector3 m_ConeDirection{ 0.0f, 1.0f, 0.0f };
	float m_ConeHeight = 4.0f;
	float m_ConeRadius = 2.0f;
	DirectX::SimpleMath::Vector3 m_CapsuleStart{ 5.0f, 1.0f, 0.0f };
	DirectX::SimpleMath::Vector3 m_CapsuleEnd{ 5.0f, 5.0f, 0.0f };
	float m_CapsuleRadius = 1.0f;
	float m_LightDirection[3] = { 1.0f, -1.0f, 0.0f };
	float m_LightColor[3] = { 1.0f, 1.0f, 1.0f };
	float m_Ambient = 0.2f;

public:
	Game(); // コンストラクタ
	~Game(); // デストラクタ

	void Init(); // 初期化
	void Update(); // 更新
	void Draw(); // 描画
	void Uninit(); // 終了処理
};
