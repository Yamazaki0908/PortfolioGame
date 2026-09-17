#include "Scene.h"

Scene::~Scene()
{
	Uninit();
}

void Scene::Init()
{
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

	// Release in reverse order so dependent objects are cleaned up first.
	for (auto it = m_Objects.rbegin(); it != m_Objects.rend(); ++it)
	{
		(*it)->Uninit();
	}

	m_Initialized = false;
}
