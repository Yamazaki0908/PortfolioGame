#pragma once

#include <SimpleMath.h>

// シーンのオブジェクトが共通で持つ、位置・回転・大きさ
struct Transform
{
	DirectX::SimpleMath::Vector3 position{ 0.0f, 0.0f, 0.0f };
	// 回転(ラジアン)。x = 上下の傾き(ピッチ)、y = 左右の向き(ヨー)、z = ひねり(ロール)
	DirectX::SimpleMath::Vector3 rotation{ 0.0f, 0.0f, 0.0f };
	DirectX::SimpleMath::Vector3 scale{ 1.0f, 1.0f, 1.0f };

	// モデルの頂点を、ワールド(ゲームの世界)の座標に変換する行列を作る
	DirectX::SimpleMath::Matrix GetWorldMatrix() const
	{
		using namespace DirectX::SimpleMath;

		const Matrix rotationMatrix = Matrix::CreateFromYawPitchRoll(
			rotation.y,
			rotation.x,
			rotation.z);
		const Matrix translationMatrix = Matrix::CreateTranslation(position);
		const Matrix scaleMatrix = Matrix::CreateScale(scale);

		// 拡大縮小 → 回転 → 移動 の順(SRT)。元の TestPlane と同じ順番にしている。
		// 順番を変えると、例えば「回転してから拡大」で形がゆがむ。
		return scaleMatrix * rotationMatrix * translationMatrix;
	}
};
