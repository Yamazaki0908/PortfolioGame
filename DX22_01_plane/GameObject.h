#pragma once

#include "Transform.h"

class Camera;

// Scene に入るすべてのオブジェクトの親クラス。
// 必要な関数だけ override すればよい(何もしない関数を最初から用意している)。
class GameObject
{
protected:
	Transform m_Transform;

public:
	// 親クラスのポインタで delete しても、子クラスのデストラクタが呼ばれるように virtual にする
	virtual ~GameObject() = default;

	virtual void Init() {}               // GPU のリソースを作るなど、最初に 1 回
	virtual void Update() {}             // 毎フレームの動き(60Hz 固定)
	virtual void Draw(Camera* camera) {} // 毎フレームの描画
	virtual void Uninit() {}             // 終了時に 1 回

	Transform& GetTransform() { return m_Transform; }
	const Transform& GetTransform() const { return m_Transform; }
};
