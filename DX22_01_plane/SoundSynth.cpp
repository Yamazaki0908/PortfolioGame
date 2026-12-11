#include "SoundSynth.h"

#include <algorithm>
#include <cmath>
#include <initializer_list>
#include <random>

namespace
{
	constexpr float kPi = 3.14159265f;

	// 乱数(種を固定して、同じ音は毎回同じ形にする)
	class Random
	{
	public:
		explicit Random(unsigned int seed) : m_Engine(seed) {}
		float Noise() { return m_Unit(m_Engine) * 2.0f - 1.0f; }                 // -1〜1
		float Range(float low, float high) { return low + (high - low) * m_Unit(m_Engine); }
	private:
		std::mt19937 m_Engine;
		std::uniform_real_distribution<float> m_Unit{ 0.0f, 1.0f };
	};

	// 1 次のローパス(cutoff より高い音をなだらかに削る)
	class LowPass
	{
	public:
		LowPass(float cutoff, int sampleRate)
			: m_Amount(1.0f - std::exp(-2.0f * kPi * cutoff / static_cast<float>(sampleRate))) {}
		float Process(float x) { m_Value += m_Amount * (x - m_Value); return m_Value; }
	private:
		float m_Amount;
		float m_Value = 0.0f;
	};

	// 共鳴フィルター(freq の高さだけを響かせる。q が大きいほど細く、長く響く)
	class Resonator
	{
	public:
		Resonator(float freq, float q, int sampleRate)
		{
			const float w0 = 2.0f * kPi * freq / static_cast<float>(sampleRate);
			const float alpha = std::sin(w0) / (2.0f * q);
			const float a0 = 1.0f + alpha;
			m_B0 = alpha / a0;
			m_A1 = -2.0f * std::cos(w0) / a0;
			m_A2 = (1.0f - alpha) / a0;
		}
		float Process(float x)
		{
			const float y = m_B0 * x - m_B0 * m_X2 - m_A1 * m_Y1 - m_A2 * m_Y2;
			m_X2 = m_X1; m_X1 = x;
			m_Y2 = m_Y1; m_Y1 = y;
			return y;
		}
	private:
		float m_B0 = 0.0f, m_A1 = 0.0f, m_A2 = 0.0f;
		float m_X1 = 0.0f, m_X2 = 0.0f, m_Y1 = 0.0f, m_Y2 = 0.0f;
	};

	std::vector<float> MakeBuffer(int sampleRate, float seconds)
	{
		return std::vector<float>(static_cast<std::size_t>(seconds * static_cast<float>(sampleRate)), 0.0f);
	}

	// 一番大きい所が peak になるように音量をそろえる
	void Normalize(std::vector<float>& samples, float peak)
	{
		float largest = 0.0f;
		for (const float sample : samples)
		{
			largest = (std::max)(largest, std::fabs(sample));
		}
		if (largest > 0.000001f)
		{
			const float scale = peak / largest;
			for (float& sample : samples)
			{
				sample *= scale;
			}
		}
	}

	// part を start 秒の所から gain 倍して足す
	void Mix(std::vector<float>& out, const std::vector<float>& part, int sampleRate, float start, float gain)
	{
		const std::size_t offset = static_cast<std::size_t>(start * static_cast<float>(sampleRate));
		for (std::size_t i = 0; i < part.size() && offset + i < out.size(); ++i)
		{
			out[offset + i] += part[i] * gain;
		}
	}

	// 帯域を絞った雑音を、attack 秒で立ち上げて decay 秒ずつ小さくする(「シャッ」「ドッ」など)
	std::vector<float> NoiseBurst(int sampleRate, float seconds, float lowCut, float highCut,
		float attack, float decay, Random& random)
	{
		std::vector<float> part = MakeBuffer(sampleRate, seconds);
		LowPass high1(highCut, sampleRate), high2(highCut, sampleRate); // 高い音を削る
		LowPass low1(lowCut, sampleRate), low2(lowCut, sampleRate);     // 低い音を削る(元の音から引く)
		for (std::size_t i = 0; i < part.size(); ++i)
		{
			const float t = static_cast<float>(i) / static_cast<float>(sampleRate);
			float x = high2.Process(high1.Process(random.Noise()));
			x -= low1.Process(x);
			x -= low2.Process(x);
			const float envelope = (attack > 0.0f && t < attack) ? t / attack : std::exp(-(t - attack) / decay);
			part[i] = x * envelope;
		}
		Normalize(part, 1.0f);
		return part;
	}

	// 低い「ドン」: 高さ from から to へ下がっていく正弦波(glide 秒で下がる)を、decay 秒ずつ小さくする
	std::vector<float> Thump(int sampleRate, float from, float to, float glide, float decay)
	{
		std::vector<float> part = MakeBuffer(sampleRate, decay * 7.0f);
		float phase = 0.0f;
		for (std::size_t i = 0; i < part.size(); ++i)
		{
			const float t = static_cast<float>(i) / static_cast<float>(sampleRate);
			const float freq = to + (from - to) * std::exp(-t / glide);
			phase += 2.0f * kPi * freq / static_cast<float>(sampleRate);
			const float attack = (std::min)(1.0f, t / 0.002f); // 立ち上がりのプチッを防ぐ
			part[i] = std::sin(phase) * std::exp(-t / decay) * attack;
		}
		Normalize(part, 1.0f);
		return part;
	}

	// 金属や硬い物の「カチッ」: ごく短い雑音(当たった瞬間)+ 響き(倍音が整数倍でない正弦波の和)。
	// freq = 一番低い響きの高さ、decay = 響きが小さくなる速さ(秒)
	std::vector<float> Click(int sampleRate, float freq, float decay, Random& random)
	{
		std::vector<float> part = MakeBuffer(sampleRate, decay * 6.0f + 0.004f);
		const float ratios[] = { 1.0f, 2.76f, 5.40f, 8.93f };  // 金属の板・棒の響き方に近い比
		const float amplitudes[] = { 1.0f, 0.6f, 0.35f, 0.2f };
		const float decays[] = { 1.0f, 0.7f, 0.5f, 0.35f };
		float phases[4];
		for (float& phase : phases)
		{
			phase = random.Range(0.0f, 2.0f * kPi);
		}
		LowPass tickLow(2000.0f, sampleRate);
		for (std::size_t i = 0; i < part.size(); ++i)
		{
			const float t = static_cast<float>(i) / static_cast<float>(sampleRate);
			// 当たった瞬間の「チッ」(高い雑音を 1.5ms)
			float tick = 0.0f;
			if (t < 0.0015f)
			{
				const float x = random.Noise();
				tick = (x - tickLow.Process(x)) * (1.0f - t / 0.0015f);
			}
			float ring = 0.0f;
			for (int k = 0; k < 4; ++k)
			{
				const float f = freq * ratios[k];
				if (f < static_cast<float>(sampleRate) * 0.45f)
				{
					ring += amplitudes[k] * std::sin(2.0f * kPi * f * t + phases[k]) * std::exp(-t / (decay * decays[k]));
				}
			}
			part[i] = tick * 0.8f + ring * (std::min)(1.0f, t / 0.0003f);
		}
		Normalize(part, 1.0f);
		return part;
	}

	// きしみ: 「ひっかかって、滑る」を細かく繰り返すパルス(1 秒に rate 回)で、木の響きを鳴らす。
	// 速さは start → middle → end へなめらかに変わる(ギィ…ィィ…という高さの揺れになる)
	std::vector<float> Creak(int sampleRate, float seconds, float rateStart, float rateMiddle, float rateEnd,
		std::initializer_list<float> resonances, float q, Random& random)
	{
		std::vector<float> part = MakeBuffer(sampleRate, seconds);
		std::vector<Resonator> filters;
		for (const float freq : resonances)
		{
			filters.emplace_back(freq, q, sampleRate);
		}
		float untilPulse = 0.0f;
		for (std::size_t i = 0; i < part.size(); ++i)
		{
			const float u = static_cast<float>(i) / static_cast<float>(part.size());
			const float rate = (1.0f - u) * (1.0f - u) * rateStart + 2.0f * u * (1.0f - u) * rateMiddle + u * u * rateEnd;
			untilPulse -= rate / static_cast<float>(sampleRate);
			float pulse = 0.0f;
			if (untilPulse <= 0.0f)
			{
				untilPulse += 1.0f + random.Noise() * 0.15f; // 間隔を少しばらつかせる
				pulse = 0.6f + 0.4f * std::fabs(random.Noise());
			}
			float y = 0.0f;
			float weight = 1.0f;
			for (Resonator& filter : filters)
			{
				y += filter.Process(pulse) * weight;
				weight *= 0.7f; // 高い響きほど小さく
			}
			part[i] = y * std::pow(std::sin(kPi * u), 0.6f);
		}
		Normalize(part, 1.0f);
		return part;
	}
}

namespace SoundSynth
{
	std::vector<float> Gunshot(int sampleRate)
	{
		Random random(101);
		std::vector<float> out = MakeBuffer(sampleRate, 1.4f);
		// 1. 破裂: 広い帯域の雑音が一瞬で立ち上がり、20ms ほどで消える。最初の 2ms は特に鋭く
		const std::vector<float> blast = NoiseBurst(sampleRate, 0.25f, 150.0f, 7000.0f, 0.0005f, 0.018f, random);
		Mix(out, blast, sampleRate, 0.0f, 1.0f);
		Mix(out, NoiseBurst(sampleRate, 0.02f, 2500.0f, 16000.0f, 0.0f, 0.0015f, random), sampleRate, 0.0f, 0.7f);
		// 2. 低い「ドン」(空気が押される重さ)
		Mix(out, Thump(sampleRate, 110.0f, 42.0f, 0.03f, 0.09f), sampleRate, 0.0f, 0.9f);
		// 3. 近くの壁からの跳ね返り(少し遅れて、小さく何回か)
		const float delays[] = { 0.011f, 0.023f, 0.037f, 0.052f };
		const float gains[] = { 0.45f, 0.33f, 0.25f, 0.18f };
		for (int i = 0; i < 4; ++i)
		{
			Mix(out, blast, sampleRate, delays[i], gains[i]);
		}
		// 4. 館に響く残響(低めの雑音が 0.3 秒ずつ小さくなる)
		Mix(out, NoiseBurst(sampleRate, 1.35f, 80.0f, 1800.0f, 0.008f, 0.32f, random), sampleRate, 0.0f, 0.35f);
		// 5. スライドが前後する機械の音
		Mix(out, Click(sampleRate, 2400.0f, 0.02f, random), sampleRate, 0.045f, 0.15f);
		// 少しだけ歪ませて(大きい所を丸めて)、迫力を出す
		Normalize(out, 1.0f);
		const float drive = 1.6f;
		for (float& sample : out)
		{
			sample = std::tanh(sample * drive) / std::tanh(drive);
		}
		Normalize(out, 0.95f);
		return out;
	}

	std::vector<float> DryFire(int sampleRate)
	{
		Random random(202);
		std::vector<float> out = MakeBuffer(sampleRate, 0.18f);
		Mix(out, Click(sampleRate, 3200.0f, 0.012f, random), sampleRate, 0.0f, 0.8f);  // 引き金
		Mix(out, Click(sampleRate, 2100.0f, 0.008f, random), sampleRate, 0.028f, 0.45f); // 撃鉄
		Mix(out, Thump(sampleRate, 300.0f, 200.0f, 0.01f, 0.01f), sampleRate, 0.0f, 0.15f);
		Normalize(out, 0.9f);
		return out;
	}

	std::vector<float> MagazineOut(int sampleRate)
	{
		Random random(303);
		std::vector<float> out = MakeBuffer(sampleRate, 0.45f);
		Mix(out, Click(sampleRate, 2600.0f, 0.01f, random), sampleRate, 0.0f, 0.7f);  // ボタンを押す
		Mix(out, NoiseBurst(sampleRate, 0.2f, 900.0f, 4000.0f, 0.06f, 0.05f, random), sampleRate, 0.03f, 0.35f); // 滑り出る
		Mix(out, Click(sampleRate, 1500.0f, 0.015f, random), sampleRate, 0.2f, 0.5f); // 抜けきる
		Normalize(out, 0.85f);
		return out;
	}

	std::vector<float> MagazineIn(int sampleRate)
	{
		Random random(404);
		std::vector<float> out = MakeBuffer(sampleRate, 0.4f);
		Mix(out, NoiseBurst(sampleRate, 0.12f, 800.0f, 3500.0f, 0.05f, 0.03f, random), sampleRate, 0.0f, 0.3f); // 差し込む
		Mix(out, Thump(sampleRate, 180.0f, 120.0f, 0.02f, 0.03f), sampleRate, 0.09f, 0.6f); // 奥まで入る
		Mix(out, Click(sampleRate, 1150.0f, 0.03f, random), sampleRate, 0.09f, 0.8f);
		Mix(out, Click(sampleRate, 2900.0f, 0.01f, random), sampleRate, 0.095f, 0.5f); // 留め具がかかる
		Normalize(out, 0.9f);
		return out;
	}

	std::vector<float> SlideRack(int sampleRate)
	{
		Random random(505);
		std::vector<float> out = MakeBuffer(sampleRate, 0.45f);
		Mix(out, Click(sampleRate, 2200.0f, 0.012f, random), sampleRate, 0.0f, 0.5f);  // つかむ
		Mix(out, NoiseBurst(sampleRate, 0.08f, 1200.0f, 5000.0f, 0.03f, 0.02f, random), sampleRate, 0.01f, 0.3f); // 引く
		Mix(out, Click(sampleRate, 3000.0f, 0.015f, random), sampleRate, 0.09f, 0.6f); // 一番後ろ
		// 離すと勢いよく戻る(一番大きい音)
		Mix(out, Click(sampleRate, 2600.0f, 0.03f, random), sampleRate, 0.2f, 1.0f);
		Mix(out, Click(sampleRate, 1300.0f, 0.025f, random), sampleRate, 0.2f, 0.6f);
		Mix(out, Thump(sampleRate, 220.0f, 150.0f, 0.02f, 0.02f), sampleRate, 0.2f, 0.4f);
		Normalize(out, 0.9f);
		return out;
	}

	std::vector<float> Footstep(int sampleRate)
	{
		Random random(606);
		std::vector<float> out = MakeBuffer(sampleRate, 0.3f);
		Mix(out, NoiseBurst(sampleRate, 0.2f, 40.0f, 700.0f, 0.002f, 0.025f, random), sampleRate, 0.0f, 1.0f); // かかと
		Mix(out, Thump(sampleRate, 95.0f, 70.0f, 0.02f, 0.035f), sampleRate, 0.0f, 0.6f);
		Mix(out, Click(sampleRate, 230.0f, 0.04f, random), sampleRate, 0.0f, 0.35f);   // 木の床が鳴る
		Mix(out, NoiseBurst(sampleRate, 0.02f, 2500.0f, 8000.0f, 0.0f, 0.004f, random), sampleRate, 0.002f, 0.15f); // 靴底
		Mix(out, NoiseBurst(sampleRate, 0.1f, 60.0f, 900.0f, 0.002f, 0.02f, random), sampleRate, 0.05f, 0.4f); // つま先
		Normalize(out, 0.9f);
		return out;
	}

	std::vector<float> FloorCreak(int sampleRate)
	{
		Random random(707);
		std::vector<float> out = MakeBuffer(sampleRate, 0.9f);
		Mix(out, Creak(sampleRate, 0.75f, 25.0f, 70.0f, 40.0f, { 620.0f, 1340.0f, 2150.0f }, 30.0f, random),
			sampleRate, 0.05f, 1.0f);
		Normalize(out, 0.8f);
		return out;
	}

	std::vector<float> FlashlightClick(int sampleRate)
	{
		Random random(808);
		std::vector<float> out = MakeBuffer(sampleRate, 0.1f);
		Mix(out, Click(sampleRate, 4200.0f, 0.006f, random), sampleRate, 0.0f, 0.8f);
		Mix(out, Click(sampleRate, 2600.0f, 0.005f, random), sampleRate, 0.012f, 0.4f);
		Mix(out, Thump(sampleRate, 400.0f, 300.0f, 0.005f, 0.006f), sampleRate, 0.0f, 0.1f);
		Normalize(out, 0.7f);
		return out;
	}

	std::vector<float> Holster(int sampleRate)
	{
		Random random(909);
		std::vector<float> out = MakeBuffer(sampleRate, 0.6f);
		// 布と革がこすれる
		Mix(out, NoiseBurst(sampleRate, 0.3f, 1200.0f, 6000.0f, 0.1f, 0.06f, random), sampleRate, 0.0f, 0.5f);
		Mix(out, NoiseBurst(sampleRate, 0.25f, 900.0f, 5000.0f, 0.06f, 0.05f, random), sampleRate, 0.14f, 0.4f);
		Mix(out, Creak(sampleRate, 0.25f, 40.0f, 60.0f, 35.0f, { 300.0f, 760.0f }, 12.0f, random), sampleRate, 0.08f, 0.2f);
		// 留め具がパチン
		Mix(out, Click(sampleRate, 1900.0f, 0.012f, random), sampleRate, 0.38f, 0.8f);
		Mix(out, Click(sampleRate, 3400.0f, 0.006f, random), sampleRate, 0.385f, 0.4f);
		Normalize(out, 0.75f);
		return out;
	}

	std::vector<float> KeyPickup(int sampleRate)
	{
		Random random(1010);
		std::vector<float> out = MakeBuffer(sampleRate, 0.7f);
		// 鍵どうしが何度か当たる(高さと時間を少しずつばらつかせる)
		const float times[] = { 0.0f, 0.03f, 0.07f, 0.12f, 0.2f };
		for (const float time : times)
		{
			const float start = time + random.Range(0.0f, 0.015f);
			Mix(out, Click(sampleRate, random.Range(2400.0f, 4200.0f), random.Range(0.05f, 0.11f), random),
				sampleRate, start, random.Range(0.4f, 0.9f));
			Mix(out, Click(sampleRate, random.Range(5000.0f, 6500.0f), 0.03f, random), sampleRate, start + 0.004f, 0.3f);
		}
		Normalize(out, 0.8f);
		return out;
	}

	std::vector<float> DoorOpen(int sampleRate)
	{
		Random random(1111);
		std::vector<float> out = MakeBuffer(sampleRate, 1.8f);
		// 取っ手と留め金がカチャ
		Mix(out, Click(sampleRate, 1700.0f, 0.02f, random), sampleRate, 0.0f, 0.8f);
		Mix(out, Click(sampleRate, 2900.0f, 0.01f, random), sampleRate, 0.01f, 0.5f);
		Mix(out, Thump(sampleRate, 160.0f, 110.0f, 0.02f, 0.02f), sampleRate, 0.0f, 0.3f);
		// 蝶番がギィィ…
		Mix(out, Creak(sampleRate, 1.3f, 18.0f, 55.0f, 30.0f, { 480.0f, 1050.0f, 1720.0f, 2600.0f }, 28.0f, random),
			sampleRate, 0.2f, 0.9f);
		Normalize(out, 0.85f);
		return out;
	}

	std::vector<float> DoorLocked(int sampleRate)
	{
		Random random(1212);
		std::vector<float> out = MakeBuffer(sampleRate, 0.55f);
		// 取っ手を何度か回そうとして、留め金に当たる
		const float times[] = { 0.0f, 0.09f, 0.17f, 0.24f };
		const float gains[] = { 1.0f, 0.8f, 0.9f, 0.5f };
		for (int i = 0; i < 4; ++i)
		{
			Mix(out, Click(sampleRate, random.Range(1400.0f, 1600.0f), 0.02f, random), sampleRate, times[i], gains[i]);
			Mix(out, Click(sampleRate, random.Range(2600.0f, 2800.0f), 0.012f, random), sampleRate, times[i], gains[i] * 0.6f);
			Mix(out, Thump(sampleRate, 130.0f, 100.0f, 0.02f, 0.025f), sampleRate, times[i], gains[i] * 0.5f);
		}
		Normalize(out, 0.85f);
		return out;
	}

	// 炎のゆらぎ: 低い雑音の大きさを、速さの変わる揺れで上下させる(「ボボボ…」という炎のはためき)。
	// rate = 1 秒あたりの揺れの回数、decay = 小さくなる速さ(秒)
	static std::vector<float> FlameFlutter(int sampleRate, float seconds, float rate, float attack, float decay, Random& random)
	{
		std::vector<float> part = MakeBuffer(sampleRate, seconds);
		LowPass soft1(420.0f, sampleRate), soft2(420.0f, sampleRate);
		LowPass rumble(70.0f, sampleRate);
		float phase = 0.0f;
		for (std::size_t i = 0; i < part.size(); ++i)
		{
			const float t = static_cast<float>(i) / static_cast<float>(sampleRate);
			float x = soft2.Process(soft1.Process(random.Noise()));
			x -= rumble.Process(x);
			// 揺れの速さも少しずつばらつかせる(同じ間隔で揺れると機械の音に聞こえる)
			phase += 2.0f * kPi * rate * random.Range(0.6f, 1.4f) / static_cast<float>(sampleRate);
			const float flutter = 0.45f + 0.55f * (0.5f + 0.5f * std::sin(phase));
			const float envelope = (attack > 0.0f && t < attack) ? t / attack : std::exp(-(t - attack) / decay);
			part[i] = x * flutter * envelope;
		}
		Normalize(part, 1.0f);
		return part;
	}

	std::vector<float> LanternFlare(int sampleRate)
	{
		Random random(1313);
		std::vector<float> out = MakeBuffer(sampleRate, 0.7f);
		// 火が燃え上がる「ボッ」: 低くこもった空気の音がふくらんで、すぐ落ち着く
		Mix(out, NoiseBurst(sampleRate, 0.5f, 50.0f, 450.0f, 0.035f, 0.11f, random), sampleRate, 0.0f, 1.0f);
		// 空気を吸い込む「フワッ」(少し高い息の音)
		Mix(out, NoiseBurst(sampleRate, 0.4f, 300.0f, 2400.0f, 0.05f, 0.09f, random), sampleRate, 0.0f, 0.3f);
		// 炎がはためいてから、静かに燃え始める
		Mix(out, FlameFlutter(sampleRate, 0.6f, 13.0f, 0.04f, 0.2f, random), sampleRate, 0.03f, 0.45f);
		// 芯がはぜる「パチッ」(短く高い音を、ばらばらの時間に)
		for (int i = 0; i < 5; ++i)
		{
			Mix(out, NoiseBurst(sampleRate, 0.02f, 1800.0f, 7000.0f, 0.0003f, 0.0025f, random), sampleRate,
				random.Range(0.02f, 0.45f), random.Range(0.12f, 0.3f));
		}
		Normalize(out, 0.55f);
		return out;
	}

	std::vector<float> LanternGutter(int sampleRate)
	{
		Random random(1515);
		std::vector<float> out = MakeBuffer(sampleRate, 0.6f);
		// 炎が苦しそうにはためいて(だんだん弱く)、最後に「フッ」と消える
		const float times[] = { 0.0f, 0.09f, 0.16f };
		const float gains[] = { 0.5f, 0.35f, 0.22f };
		for (int i = 0; i < 3; ++i)
		{
			Mix(out, FlameFlutter(sampleRate, 0.12f, 22.0f, 0.01f, 0.04f, random), sampleRate, times[i], gains[i]);
		}
		Mix(out, NoiseBurst(sampleRate, 0.35f, 250.0f, 3000.0f, 0.012f, 0.07f, random), sampleRate, 0.21f, 0.6f);
		Mix(out, NoiseBurst(sampleRate, 0.3f, 60.0f, 350.0f, 0.01f, 0.06f, random), sampleRate, 0.21f, 0.4f);
		Normalize(out, 0.45f);
		return out;
	}

	std::vector<float> LanternBreak(int sampleRate)
	{
		Random random(1414);
		std::vector<float> out = MakeBuffer(sampleRate, 1.3f);
		// ガラスの窓が割れる「ガシャッ」(鋭い割れ目の音 + 枠に響く低い音)
		Mix(out, NoiseBurst(sampleRate, 0.15f, 1200.0f, 12000.0f, 0.0005f, 0.015f, random), sampleRate, 0.0f, 1.0f);
		Mix(out, Thump(sampleRate, 180.0f, 110.0f, 0.02f, 0.035f), sampleRate, 0.0f, 0.35f);
		// 揺さぶられた真鍮の枠がカランと鳴る
		Mix(out, Click(sampleRate, random.Range(900.0f, 1100.0f), 0.12f, random), sampleRate, 0.01f, 0.35f);
		Mix(out, Click(sampleRate, random.Range(1300.0f, 1500.0f), 0.08f, random), sampleRate, 0.09f, 0.2f);
		// ガラスの破片が床に落ちてチリチリ鳴る(高い響きを時間をずらして何度も)
		for (int i = 0; i < 16; ++i)
		{
			const float start = 0.004f + random.Range(0.0f, 0.05f) + (i >= 8 ? random.Range(0.25f, 0.55f) : 0.0f);
			const float gain = i >= 8 ? random.Range(0.08f, 0.22f) : random.Range(0.2f, 0.5f);
			Mix(out, Click(sampleRate, random.Range(3800.0f, 7500.0f), random.Range(0.02f, 0.06f), random),
				sampleRate, start, gain);
		}
		// 吹き込んだ風で炎が「フッ」と消える
		Mix(out, NoiseBurst(sampleRate, 0.3f, 200.0f, 2500.0f, 0.01f, 0.06f, random), sampleRate, 0.05f, 0.45f);
		Normalize(out, 0.9f);
		return out;
	}
}
