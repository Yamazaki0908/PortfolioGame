#pragma once

#include <cstdint>
#include <vector>

struct IXAudio2;
struct IXAudio2MasteringVoice;
struct IXAudio2SourceVoice;

// =============================================================================
// 効果音を鳴らす(XAudio2)
//
// 音の素材:
//   1. assets/sound/<名前>.wav があれば、それを使う(好きな音に差し替えられる)
//   2. なければ、SoundSynth でプログラムで作った音を使う(ファイルがなくても鳴る)
//   読み込んだ WAV は、すべて同じ形式(モノラル・16 ビット・44100Hz)に直してから使う。
//   形式がそろっていると、鳴らす係(ボイス)を前もって作っておき、どの音にも使い回せる。
//
// 鳴らし方:
//   Play(音, 音量, 高さ) を呼ぶと、空いているボイスで 1 回鳴らす。
//   同時に鳴らせるのは kVoiceCount 個まで。全部ふさがっていたら、一番前に鳴らし始めたものを止めて使う。
//   高さ(pitch)は 1 = そのまま、2 = 1 オクターブ上。足音などは毎回少し変えて、同じ音の繰り返しに聞こえないようにする。
// =============================================================================
class SoundEffects
{
public:
	enum class Id
	{
		Gunshot,         // 発砲
		DryFire,         // 弾切れのカチッ
		MagazineOut,     // マガジンを抜く
		MagazineIn,      // マガジンを差し込む
		SlideRack,       // スライドを引いて戻す
		Footstep,        // 足音(1 歩)
		FloorCreak,      // 床板のきしみ
		FlashlightClick, // 懐中電灯のスイッチ
		Holster,         // 持ち替え
		KeyPickup,       // 鍵を拾う
		DoorOpen,        // 扉を開ける
		DoorLocked,      // 鍵のかかった扉
		LanternFlare,    // ランタンの火が燃え上がる(タイトル画面で、消えていた火が戻るとき)
		LanternGutter,   // ランタンの火が揺らいで消える(タイトル画面の長い暗転の始まり)
		LanternBreak,    // ランタンのガラスが割れて火が消える(タイトル画面で決定を押したとき)
		Count,
	};

	struct Settings
	{
		float masterVolume = 0.8f;  // 全体の音量
		// 足音の音量(動き方ごと)
		float walkStepVolume = 0.45f;
		float runStepVolume = 0.85f;
		float crouchStepVolume = 0.15f;
		float aimStepVolume = 0.35f;
		float stepPitchVariation = 0.08f; // 足音の高さを毎回これだけばらつかせる(0.08 = ±8%)
		float creakChance = 0.06f;        // 1 歩ごとに、床板がきしむ確率
	};

	static constexpr int kSampleRate = 44100;
	static constexpr int kVoiceCount = 24;

	// XAudio2 を用意して、すべての音を作る(読み込む)。失敗しても(音の出る機器がないなど)ゲームは続けられる
	bool Init(const char* folder);
	void Uninit();

	// 音を 1 回鳴らす。volume は 0〜1(masterVolume も掛かる)、pitch は高さの倍率
	void Play(Id id, float volume = 1.0f, float pitch = 1.0f);
	// 高さを ±pitchVariation の範囲でばらつかせて鳴らす(0.05 = ±5%)
	void PlayVaried(Id id, float volume, float pitchVariation);
	// 足音を 1 歩鳴らす(高さを少しばらつかせ、ときどき床板がきしむ)
	void PlayFootstep(float volume);

	bool IsReady() const { return m_Ready; }
	// その音を WAV ファイルから読み込んだか(false ならプログラムで作った音)
	bool IsFromFile(Id id) const { return m_Clips[static_cast<int>(id)].fromFile; }
	float GetDuration(Id id) const;
	// ファイル名(拡張子なし)。assets/sound/<これ>.wav を置くと差し替わる
	static const char* GetFileName(Id id);
	// デバッグ画面に出す名前
	static const char* GetLabel(Id id);
	Settings& GetSettings() { return m_Settings; }

private:
	struct Clip
	{
		std::vector<std::int16_t> samples; // モノラル・16 ビット・kSampleRate
		bool fromFile = false;
	};
	struct Voice
	{
		IXAudio2SourceVoice* voice = nullptr;
		unsigned long long startedAt = 0; // 鳴らし始めた順番(全部ふさがっていたとき、古いものから止める)
	};

	// path の WAV を読み込み、モノラル・16 ビット・kSampleRate に直す。読めなければ false
	static bool LoadWave(const char* path, std::vector<std::int16_t>& out);
	static std::vector<float> Synthesize(Id id);
	static std::vector<std::int16_t> ToPcm(const std::vector<float>& samples);

	Settings m_Settings;
	IXAudio2* m_XAudio = nullptr;
	IXAudio2MasteringVoice* m_Master = nullptr;
	Voice m_Voices[kVoiceCount];
	Clip m_Clips[static_cast<int>(Id::Count)];
	unsigned long long m_PlayCount = 0;
	unsigned int m_RandomState = 12345u; // 足音のばらつき用(簡単な乱数)
	bool m_Ready = false;

	float RandomUnit(); // 0〜1
};
