#pragma once

#include "Transform.h"

class Camera;

// Base class for objects that live in a Scene.
class GameObject
{
protected:
	Transform m_Transform;

public:
	virtual ~GameObject() = default;

	virtual void Init() {}
	virtual void Update() {}
	virtual void Draw(Camera* camera) {}
	virtual void Uninit() {}

	Transform& GetTransform() { return m_Transform; }
	const Transform& GetTransform() const { return m_Transform; }
};
