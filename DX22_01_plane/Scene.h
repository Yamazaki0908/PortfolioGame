#pragma once

#include <cstddef>
#include <memory>
#include <type_traits>
#include <utility>
#include <vector>

#include "GameObject.h"

// Owns and updates all runtime objects in the current scene.
class Scene
{
private:
	std::vector<std::unique_ptr<GameObject>> m_Objects;
	bool m_Initialized = false;

public:
	~Scene();

	template <typename T, typename... Args>
	T* AddObject(Args&&... args)
	{
		static_assert(std::is_base_of<GameObject, T>::value,
			"Scene objects must derive from GameObject");

		auto object = std::make_unique<T>(std::forward<Args>(args)...);
		T* objectPointer = object.get();
		m_Objects.push_back(std::move(object));

		if (m_Initialized)
		{
			objectPointer->Init();
		}

		return objectPointer;
	}

	void Init();
	void Update();
	void Draw(Camera* camera);
	void Uninit();

	std::size_t GetObjectCount() const { return m_Objects.size(); }
};
