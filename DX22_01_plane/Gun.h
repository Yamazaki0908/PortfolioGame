#pragma once

#include <SimpleMath.h>

// =============================================================================
// 拳銃(弾の数・撃つ間隔・リロード・狙いの絞り)
//
// 撃てるのは、銃を構えきっている(構えのアニメーションが上がりきった)ときだけ。
// 弾がどこへ飛び、何に当たるかは Game が調べる(カメラと当たり判定と敵を知っているので)。
// このクラスは「今撃てるか」と「撃ったときの散らばり」と、撃った後の演出の時間だけを持つ。
//
// 狙いの絞り(focus):
//   構えた直後は狙いが広く(弾が散らばる)、止まって構えているとだんだん絞れていく。
//   歩くと絞りきれず、撃つと反動で少し広がる。画面の円の大きさで見せる。
// =============================================================================
class Gun
{
public:
	struct Settings
	{
		// ---- 弾 ----
		int magazineSize = 9;       // マガジンに入る弾の数(P220 は 9 発)
		int startReserve = 18;      // 最初に持っている予備の弾
		bool infiniteAmmo = false;  // デバッグ用: 弾が減らない
		float fireInterval = 0.3f;  // 次に撃てるまでの時間(秒)
		float reloadTime = 1.8f;    // リロードにかかる時間(秒)
		float minAimWeight = 0.85f; // 構えがここまで上がったら撃てる(0〜1)

		// ---- 狙いの絞り ----
		float spreadMaxDeg = 3.0f;    // 一番広いときの散らばり(度)
		float spreadMinDeg = 0.2f;    // 絞りきったときの散らばり(度)
		float focusTime = 1.2f;       // 止まって構えてから、絞りきるまでの時間(秒)
		float movingFocusMax = 0.35f; // 歩いている間は、ここまでしか絞れない(0〜1)
		float shotFocusLoss = 0.6f;   // 1 発撃つと、絞りがこれだけ戻る(0〜1)

		// ---- 当たったとき ----
		float range = 40.0f;      // 弾が届く距離(m)
		int bodyDamage = 1;       // 体に当たったときのダメージ
		int headDamage = 3;       // 頭に当たったときのダメージ
		float headSize = 0.3f;    // 頭のてっぺんから、この高さまでを頭とみなす(m)

		// ---- 銃声(敵に聞こえる) ----
		float noiseRadius = 22.0f;   // この距離まで聞こえる(m)
		float noiseStrength = 1.2f;  // すぐ近くで聞いたときに上がる警戒度
		float noiseWallFactor = 0.5f; // 壁越しに聞いたときの倍率

		// ---- 演出 ----
		DirectX::SimpleMath::Vector3 muzzleOffset{ 0.0f, 3.0f, 16.0f }; // 握る位置から見た銃口(右・上・前、cm)
		float flashDuration = 0.06f; // 銃口の光が消えるまでの時間(秒)
		float flashRange = 8.0f;     // 銃口の光が届く距離(m)
		float flashIntensity = 4.0f; // 銃口の光の明るさ
		float recoilCameraDeg = 1.5f; // 撃ったときにカメラが跳ね上がる角度(度)
		float hitMarkerTime = 0.2f;  // 当たったとき、画面の円が赤くなる時間(秒)
	};

	// TryFire の結果
	enum class FireResult
	{
		NotReady, // 撃てない(撃つ間隔の途中・リロード中)
		Fired,    // 撃った
		Empty,    // 弾がない(カチッ)
	};

	// 弾を最初の数に戻す(ゲームのやり直し)
	void Reset();
	// 毎フレーム。aiming = 構えている、moving = 歩いている
	void Update(float deltaTime, bool aiming, bool moving);
	// 撃とうとする。撃てたら弾を 1 発減らし、絞りを広げ、銃口の光を付ける
	FireResult TryFire();
	// リロードを始める(マガジンが満タン、予備がない、リロード中なら何もしない)
	bool StartReload();
	// 当たったことを画面に出す(円を赤くする)
	void NotifyHit() { m_HitMarker = m_Settings.hitMarkerTime; }

	int GetMagazine() const { return m_Magazine; }
	int GetReserve() const { return m_Reserve; }
	void AddReserve(int count) { m_Reserve += count; }
	bool IsReloading() const { return m_ReloadTimer > 0.0f; }
	// リロードの進み具合(0〜1)
	float GetReloadProgress() const;
	float GetFocus() const { return m_Focus; }
	// 今の散らばり(弾が飛ぶ向きが、狙いからどれだけずれうるか。ラジアン)
	float GetSpreadRadians() const;
	// 銃口の光の強さ(1 = 撃った瞬間、0 = 消えた)
	float GetFlashAmount() const;
	// 当たったときの印の強さ(1 = 当たった瞬間、0 = 消えた)
	float GetHitMarkerAmount() const;
	// 撃った回数(撃つたびに 1 増える。演出が「新しく撃った」ことを知るため)
	int GetShotSerial() const { return m_ShotSerial; }

	Settings& GetSettings() { return m_Settings; }
	const Settings& GetSettings() const { return m_Settings; }

private:
	Settings m_Settings;
	int m_Magazine = 9;
	int m_Reserve = 18;
	float m_Cooldown = 0.0f;    // 次に撃てるまでの残り時間
	float m_ReloadTimer = 0.0f; // リロードの残り時間(0 = リロードしていない)
	float m_Focus = 0.0f;       // 狙いの絞り(0 = 広い、1 = 絞りきった)
	float m_Flash = 0.0f;       // 銃口の光の残り時間
	float m_HitMarker = 0.0f;   // 当たったときの印の残り時間
	int m_ShotSerial = 0;
};
