#include "SoundEffects.h"

#include <Windows.h>
#include <xaudio2.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <iterator>
#include <string>

#include "SoundSynth.h"

#pragma comment(lib, "xaudio2.lib")

namespace
{
	// 音ごとの、ファイル名(assets/sound/<これ>.wav)とデバッグ画面の名前
	struct SoundInfo
	{
		const char* fileName;
		const char* label;
	};
	constexpr SoundInfo kSounds[] =
	{
		{ "gunshot", u8"発砲" },
		{ "dry_fire", u8"弾切れのカチッ" },
		{ "magazine_out", u8"マガジンを抜く" },
		{ "magazine_in", u8"マガジンを差す" },
		{ "slide_rack", u8"スライドを引く" },
		{ "footstep", u8"足音" },
		{ "floor_creak", u8"床のきしみ" },
		{ "flashlight_click", u8"懐中電灯のスイッチ" },
		{ "holster", u8"持ち替え" },
		{ "key_pickup", u8"鍵を拾う" },
		{ "door_open", u8"扉を開ける" },
		{ "door_locked", u8"鍵のかかった扉" },
		{ "lantern_flare", u8"ランタンの火が燃え上がる" },
		{ "lantern_gutter", u8"ランタンの火が消える" },
		{ "lantern_break", u8"ランタンが割れる" },
	};
	static_assert(sizeof(kSounds) / sizeof(kSounds[0]) == static_cast<int>(SoundEffects::Id::Count),
		"kSounds must have one entry per SoundEffects::Id");

	void Log(const char* message)
	{
		OutputDebugStringA(message);
		std::fputs(message, stdout);
	}

	// リトルエンディアンの整数を読む
	template <typename T>
	T Read(const char* bytes)
	{
		T value{};
		std::memcpy(&value, bytes, sizeof(T));
		return value;
	}
}

const char* SoundEffects::GetFileName(Id id)
{
	return kSounds[static_cast<int>(id)].fileName;
}

const char* SoundEffects::GetLabel(Id id)
{
	return kSounds[static_cast<int>(id)].label;
}

float SoundEffects::GetDuration(Id id) const
{
	return static_cast<float>(m_Clips[static_cast<int>(id)].samples.size()) / static_cast<float>(kSampleRate);
}

std::vector<float> SoundEffects::Synthesize(Id id)
{
	switch (id)
	{
	case Id::Gunshot: return SoundSynth::Gunshot(kSampleRate);
	case Id::DryFire: return SoundSynth::DryFire(kSampleRate);
	case Id::MagazineOut: return SoundSynth::MagazineOut(kSampleRate);
	case Id::MagazineIn: return SoundSynth::MagazineIn(kSampleRate);
	case Id::SlideRack: return SoundSynth::SlideRack(kSampleRate);
	case Id::Footstep: return SoundSynth::Footstep(kSampleRate);
	case Id::FloorCreak: return SoundSynth::FloorCreak(kSampleRate);
	case Id::FlashlightClick: return SoundSynth::FlashlightClick(kSampleRate);
	case Id::Holster: return SoundSynth::Holster(kSampleRate);
	case Id::KeyPickup: return SoundSynth::KeyPickup(kSampleRate);
	case Id::DoorOpen: return SoundSynth::DoorOpen(kSampleRate);
	case Id::DoorLocked: return SoundSynth::DoorLocked(kSampleRate);
	case Id::LanternFlare: return SoundSynth::LanternFlare(kSampleRate);
	case Id::LanternGutter: return SoundSynth::LanternGutter(kSampleRate);
	case Id::LanternBreak: return SoundSynth::LanternBreak(kSampleRate);
	default: return {};
	}
}

std::vector<std::int16_t> SoundEffects::ToPcm(const std::vector<float>& samples)
{
	std::vector<std::int16_t> pcm(samples.size());
	for (std::size_t i = 0; i < samples.size(); ++i)
	{
		const float clamped = (std::max)(-1.0f, (std::min)(1.0f, samples[i]));
		pcm[i] = static_cast<std::int16_t>(std::lround(clamped * 32767.0f));
	}
	return pcm;
}

bool SoundEffects::LoadWave(const char* path, std::vector<std::int16_t>& out)
{
	std::ifstream file(path, std::ios::binary);
	if (!file)
	{
		return false;
	}
	const std::vector<char> data((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());
	if (data.size() < 12 || std::memcmp(data.data(), "RIFF", 4) != 0 || std::memcmp(data.data() + 8, "WAVE", 4) != 0)
	{
		return false;
	}

	// ---- チャンク(「fmt 」= 形式、「data」= 音の波)を探す ----
	std::uint16_t format = 0, channels = 0, bits = 0;
	std::uint32_t rate = 0;
	const char* wave = nullptr;
	std::size_t waveBytes = 0;
	std::size_t position = 12;
	while (position + 8 <= data.size())
	{
		const std::uint32_t size = Read<std::uint32_t>(data.data() + position + 4);
		const char* body = data.data() + position + 8;
		const std::size_t available = (std::min)(static_cast<std::size_t>(size), data.size() - position - 8);
		if (std::memcmp(data.data() + position, "fmt ", 4) == 0 && available >= 16)
		{
			format = Read<std::uint16_t>(body);
			channels = Read<std::uint16_t>(body + 2);
			rate = Read<std::uint32_t>(body + 4);
			bits = Read<std::uint16_t>(body + 14);
			if (format == 0xFFFE && available >= 26)
			{
				format = Read<std::uint16_t>(body + 24); // WAVE_FORMAT_EXTENSIBLE: 本当の形式はサブフォーマットの先頭
			}
		}
		else if (std::memcmp(data.data() + position, "data", 4) == 0)
		{
			wave = body;
			waveBytes = available;
		}
		position += 8 + static_cast<std::size_t>(size) + (size & 1u);
	}
	const bool pcm = format == 1 && (bits == 8 || bits == 16 || bits == 24 || bits == 32);
	const bool floating = format == 3 && bits == 32;
	if (wave == nullptr || channels == 0 || rate == 0 || !(pcm || floating))
	{
		return false;
	}

	// ---- -1〜1 のモノラルにする(ステレオなどは左右の平均)----
	const std::size_t bytesPerSample = bits / 8;
	const std::size_t frames = waveBytes / (bytesPerSample * channels);
	std::vector<float> mono(frames, 0.0f);
	for (std::size_t frame = 0; frame < frames; ++frame)
	{
		float sum = 0.0f;
		for (std::size_t channel = 0; channel < channels; ++channel)
		{
			const char* sample = wave + (frame * channels + channel) * bytesPerSample;
			float value = 0.0f;
			if (floating)
			{
				value = Read<float>(sample);
			}
			else if (bits == 8)
			{
				value = (static_cast<float>(static_cast<unsigned char>(sample[0])) - 128.0f) / 128.0f;
			}
			else if (bits == 16)
			{
				value = static_cast<float>(Read<std::int16_t>(sample)) / 32768.0f;
			}
			else if (bits == 24)
			{
				std::int32_t whole = (static_cast<unsigned char>(sample[0])) |
					(static_cast<unsigned char>(sample[1]) << 8) |
					(static_cast<std::int32_t>(static_cast<signed char>(sample[2])) << 16);
				value = static_cast<float>(whole) / 8388608.0f;
			}
			else
			{
				value = static_cast<float>(Read<std::int32_t>(sample)) / 2147483648.0f;
			}
			sum += value;
		}
		mono[frame] = sum / static_cast<float>(channels);
	}

	// ---- kSampleRate に直す(となりの 2 点の間を直線でつなぐ)----
	if (rate != static_cast<std::uint32_t>(kSampleRate) && frames > 1)
	{
		const double step = static_cast<double>(rate) / static_cast<double>(kSampleRate);
		const std::size_t outFrames = static_cast<std::size_t>(static_cast<double>(frames - 1) / step);
		std::vector<float> resampled(outFrames);
		for (std::size_t i = 0; i < outFrames; ++i)
		{
			const double source = static_cast<double>(i) * step;
			const std::size_t index = static_cast<std::size_t>(source);
			const float fraction = static_cast<float>(source - static_cast<double>(index));
			resampled[i] = mono[index] + (mono[index + 1] - mono[index]) * fraction;
		}
		mono.swap(resampled);
	}
	out = ToPcm(mono);
	return !out.empty();
}

bool SoundEffects::Init(const char* folder)
{
	// ---- 1. 音を用意する: WAV があれば読み込み、なければプログラムで作る ----
	for (int i = 0; i < static_cast<int>(Id::Count); ++i)
	{
		const Id id = static_cast<Id>(i);
		Clip& clip = m_Clips[i];
		const std::string path = std::string(folder) + GetFileName(id) + ".wav";
		clip.fromFile = LoadWave(path.c_str(), clip.samples);
		if (!clip.fromFile)
		{
			clip.samples = ToPcm(Synthesize(id));
		}
		char line[160];
		std::snprintf(line, sizeof(line), "Sound: %-16s %.2f s (%s)\n", GetFileName(id), GetDuration(id),
			clip.fromFile ? path.c_str() : "synthesized");
		Log(line);
	}

	// ---- 2. XAudio2 と、鳴らす係(ボイス)を前もって作る ----
	if (FAILED(XAudio2Create(&m_XAudio, 0, XAUDIO2_DEFAULT_PROCESSOR)))
	{
		Log("Sound: XAudio2Create failed (no sound)\n");
		m_XAudio = nullptr;
		return false;
	}
	if (FAILED(m_XAudio->CreateMasteringVoice(&m_Master)))
	{
		Log("Sound: no audio device (no sound)\n");
		Uninit();
		return false;
	}
	WAVEFORMATEX format{};
	format.wFormatTag = WAVE_FORMAT_PCM;
	format.nChannels = 1;
	format.nSamplesPerSec = kSampleRate;
	format.wBitsPerSample = 16;
	format.nBlockAlign = 2;
	format.nAvgBytesPerSec = kSampleRate * 2;
	for (Voice& voice : m_Voices)
	{
		// 高さは最大で 2 倍(1 オクターブ上)まで変えられるようにしておく
		if (FAILED(m_XAudio->CreateSourceVoice(&voice.voice, &format, 0, 2.0f)))
		{
			voice.voice = nullptr;
			continue;
		}
		voice.voice->Start(0); // 音を渡せば、すぐ鳴る状態にしておく
	}
	m_Ready = true;
	return true;
}

void SoundEffects::Uninit()
{
	m_Ready = false;
	for (Voice& voice : m_Voices)
	{
		if (voice.voice != nullptr)
		{
			voice.voice->DestroyVoice();
			voice.voice = nullptr;
		}
	}
	if (m_Master != nullptr)
	{
		m_Master->DestroyVoice();
		m_Master = nullptr;
	}
	if (m_XAudio != nullptr)
	{
		m_XAudio->Release();
		m_XAudio = nullptr;
	}
}

void SoundEffects::Play(Id id, float volume, float pitch)
{
	if (!m_Ready)
	{
		return;
	}
	const Clip& clip = m_Clips[static_cast<int>(id)];
	if (clip.samples.empty())
	{
		return;
	}

	// 空いているボイス(渡した音を鳴らし終えたもの)を探す。なければ一番前に鳴らし始めたものを止めて使う
	Voice* chosen = nullptr;
	Voice* oldest = nullptr;
	for (Voice& voice : m_Voices)
	{
		if (voice.voice == nullptr)
		{
			continue;
		}
		XAUDIO2_VOICE_STATE state;
		voice.voice->GetState(&state, XAUDIO2_VOICE_NOSAMPLESPLAYED);
		if (state.BuffersQueued == 0)
		{
			chosen = &voice;
			break;
		}
		if (oldest == nullptr || voice.startedAt < oldest->startedAt)
		{
			oldest = &voice;
		}
	}
	if (chosen == nullptr)
	{
		chosen = oldest;
		if (chosen == nullptr)
		{
			return;
		}
		chosen->voice->Stop();
		chosen->voice->FlushSourceBuffers();
		chosen->voice->Start(0);
	}

	XAUDIO2_BUFFER buffer{};
	buffer.AudioBytes = static_cast<UINT32>(clip.samples.size() * sizeof(std::int16_t));
	buffer.pAudioData = reinterpret_cast<const BYTE*>(clip.samples.data());
	buffer.Flags = XAUDIO2_END_OF_STREAM;
	chosen->voice->SetVolume((std::max)(0.0f, (std::min)(1.0f, volume)) * m_Settings.masterVolume);
	chosen->voice->SetFrequencyRatio((std::max)(0.25f, (std::min)(2.0f, pitch)));
	chosen->voice->SubmitSourceBuffer(&buffer);
	chosen->startedAt = ++m_PlayCount;
}

void SoundEffects::PlayVaried(Id id, float volume, float pitchVariation)
{
	Play(id, volume, 1.0f + (RandomUnit() * 2.0f - 1.0f) * pitchVariation);
}

void SoundEffects::PlayFootstep(float volume)
{
	// 高さと大きさを毎回少し変える(同じ音の繰り返しに聞こえないように)
	const float stepVolume = volume * (0.85f + 0.3f * RandomUnit());
	PlayVaried(Id::Footstep, stepVolume, m_Settings.stepPitchVariation);
	// ときどき床板がきしむ(古い館らしさ)
	if (RandomUnit() < m_Settings.creakChance)
	{
		PlayVaried(Id::FloorCreak, volume * 0.7f, 0.1f);
	}
}

float SoundEffects::RandomUnit()
{
	// xorshift(速くて簡単な乱数)
	m_RandomState ^= m_RandomState << 13;
	m_RandomState ^= m_RandomState >> 17;
	m_RandomState ^= m_RandomState << 5;
	return static_cast<float>(m_RandomState & 0xFFFFFFu) / static_cast<float>(0x1000000);
}
