#pragma once

#include <algorithm>
#include <cmath>

// =============================================================================
// 撃ったときの反動の動き(減衰するばね)
//
// Kick で弾くと、すばやく跳ね上がり(約 0.05 秒で一番上)、少しだけ行き過ぎて戻ってから止まる。
// 「一瞬で跳ね上がって、なめらかに戻る」だけの動きより、手で反動を受け止めているように見える。
// 続けて撃つと、動きが重なる(弾くたびに速さを足す)。
//
//   frequency: 1 秒に揺れる回数(大きいほど速く跳ね上がり、速く戻る)
//   damping  : 揺れの収まりやすさ(0〜1。1 に近いほど行き過ぎない)
// =============================================================================
struct RecoilSpring
{
	float position = 0.0f; // 今の跳ね上がり(Kick に渡した peak と同じ単位)
	float velocity = 0.0f;

	void Reset()
	{
		position = 0.0f;
		velocity = 0.0f;
	}

	// 止まっているところを弾いたとき、一番上で position がちょうど peak になるように速さを足す
	void Kick(float peak, float frequency, float damping)
	{
		const float omega = AngularFrequency(frequency);
		const float zeta = ClampDamping(damping);
		const float damped = omega * std::sqrt(1.0f - zeta * zeta);
		// 弾いた後の動き: position = v / damped × e^(-zeta omega t) × sin(damped t)。
		// 一番上になる時刻 tp と、そのときの高さ(v = 1 のとき)から、必要な速さを求める
		const float peakTime = std::atan2(damped, zeta * omega) / damped;
		const float peakPerVelocity = std::exp(-zeta * omega * peakTime) * std::sin(damped * peakTime) / damped;
		velocity += peak / (std::max)(peakPerVelocity, 0.0001f);
	}

	void Update(float deltaTime, float frequency, float damping)
	{
		const float omega = AngularFrequency(frequency);
		const float zeta = ClampDamping(damping);
		// 細かく分けて進める(速いばねでも、1 フレームで行き過ぎて暴れないように)
		constexpr int kSteps = 4;
		const float step = deltaTime / kSteps;
		for (int i = 0; i < kSteps; ++i)
		{
			velocity += (-omega * omega * position - 2.0f * zeta * omega * velocity) * step;
			position += velocity * step;
		}
	}

	// 撃つたびに変える左右のぶれ用: -1〜1 の乱数(seed は呼ぶたびに進む)
	static float RandomSigned(unsigned int& seed)
	{
		seed ^= seed << 13;
		seed ^= seed >> 17;
		seed ^= seed << 5;
		return static_cast<float>(seed % 20001u) / 10000.0f - 1.0f;
	}

private:
	static float AngularFrequency(float frequency) { return 6.2831853f * (std::max)(frequency, 0.1f); }
	static float ClampDamping(float damping) { return std::clamp(damping, 0.05f, 0.95f); }
};
