#pragma once

#include <SimpleMath.h>

// Common position, rotation, and scale data for scene objects.
struct Transform
{
	DirectX::SimpleMath::Vector3 position{ 0.0f, 0.0f, 0.0f };
	DirectX::SimpleMath::Vector3 rotation{ 0.0f, 0.0f, 0.0f };
	DirectX::SimpleMath::Vector3 scale{ 1.0f, 1.0f, 1.0f };

	DirectX::SimpleMath::Matrix GetWorldMatrix() const
	{
		using namespace DirectX::SimpleMath;

		const Matrix rotationMatrix = Matrix::CreateFromYawPitchRoll(
			rotation.y,
			rotation.x,
			rotation.z);
		const Matrix translationMatrix = Matrix::CreateTranslation(position);
		const Matrix scaleMatrix = Matrix::CreateScale(scale);

		// Keep the same SRT order that the original TestPlane used.
		return scaleMatrix * rotationMatrix * translationMatrix;
	}
};
