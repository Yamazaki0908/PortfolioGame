#pragma once

#include <cstddef>
#include <memory>
#include <type_traits>
#include <utility>
#include <vector>

#include "GameObject.h"

// 今のシーンにあるオブジェクトをまとめて持ち、Init / Update / Draw / Uninit を
// 追加した順にまとめて呼ぶ。オブジェクトの寿命(delete)もシーンが管理する。
class Scene
{
private:
	// unique_ptr なので、シーンが消えるときにオブジェクトも自動で delete される
	std::vector<std::unique_ptr<GameObject>> m_Objects;
	bool m_Initialized = false;

public:
	~Scene();

	// オブジェクトを作ってシーンに追加し、そのポインタを返す。
	// 例: Player* player = scene.AddObject<Player>(&collision, spawn);
	// 引数は T のコンストラクタにそのまま渡される。
	template <typename T, typename... Args>
	T* AddObject(Args&&... args)
	{
		// GameObject を継承していないクラスを入れようとしたら、コンパイル時にエラーにする
		static_assert(std::is_base_of<GameObject, T>::value,
			"Scene objects must derive from GameObject");

		auto object = std::make_unique<T>(std::forward<Args>(args)...);
		T* objectPointer = object.get();
		m_Objects.push_back(std::move(object));

		// シーンの初期化が済んだ後に追加されたものは、ここで初期化する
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
