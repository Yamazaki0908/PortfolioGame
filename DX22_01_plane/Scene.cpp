#include "Scene.h"

Scene::~Scene()
{
	Uninit();
}

void Scene::Init()
{
	// 2 回呼ばれても、オブジェクトを 2 回初期化しない
	if (m_Initialized)
	{
		return;
	}

	for (const std::unique_ptr<GameObject>& object : m_Objects)
	{
		object->Init();
	}

	m_Initialized = true;
}

void Scene::Update()
{
	if (!m_Initialized)
	{
		return;
	}

	// 追加した順に更新する(例: プレイヤーを先に動かしてから、敵がそれを見る)
	for (const std::unique_ptr<GameObject>& object : m_Objects)
	{
		object->Update();
	}
}

void Scene::Draw(Camera* camera)
{
	if (!m_Initialized)
	{
		return;
	}

	for (const std::unique_ptr<GameObject>& object : m_Objects)
	{
		object->Draw(camera);
	}
}

void Scene::Uninit()
{
	if (!m_Initialized)
	{
		return;
	}

	// 追加したのと逆の順に終了する。後から追加したものは先に追加したものを
	// 使っていることがあるので、使う側から先に片付ける。
	for (auto it = m_Objects.rbegin(); it != m_Objects.rend(); ++it)
	{
		(*it)->Uninit();
	}

	m_Initialized = false;
}
