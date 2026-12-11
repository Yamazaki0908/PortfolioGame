#pragma once

#include <vector>

// =============================================================================
// 効果音をプログラムで作る(音のファイルを使わない)
//
// どの音も「雑音(ノイズ)」「正弦波」「フィルター(高い音・低い音を削る、ある高さだけ響かせる)」
// 「音量の変化(エンベロープ)」の組み合わせで作る。
//   - 銃声: 一瞬の破裂音 + 低いドンという響き + 館の壁に跳ね返る残響
//   - 金属のカチッ: ごく短い雑音で、金属の響き(共鳴フィルター)を鳴らす
//   - 足音: 低い雑音のドン + 木の床の響き
//   - きしみ: 「ひっかかって滑る」を細かく繰り返すパルスで、木の響きを鳴らす
//   - 炎: こもった低い雑音のふくらみ(ボッ)と、大きさが不規則に揺れる雑音(はためき)
//
// 返すのは sampleRate(1 秒あたりの点の数)で並べた -1〜1 の音の波(モノラル)。
// 同じ音は毎回同じ形になる(乱数の種を固定している)。
// =============================================================================
namespace SoundSynth
{
	std::vector<float> Gunshot(int sampleRate);         // 拳銃の発砲(屋内の残響つき)
	std::vector<float> DryFire(int sampleRate);         // 弾切れで引き金を引いた(カチッ)
	std::vector<float> MagazineOut(int sampleRate);     // マガジンを抜く
	std::vector<float> MagazineIn(int sampleRate);      // マガジンを差し込む
	std::vector<float> SlideRack(int sampleRate);       // スライドを引いて戻す(弾を込める)
	std::vector<float> Footstep(int sampleRate);        // 木の床の足音(1 歩)
	std::vector<float> FloorCreak(int sampleRate);      // 床板のきしみ
	std::vector<float> FlashlightClick(int sampleRate); // 懐中電灯のスイッチ
	std::vector<float> Holster(int sampleRate);         // 持ち替え(布がこすれて、留め具がパチン)
	std::vector<float> KeyPickup(int sampleRate);       // 鍵を拾う(じゃらっ)
	std::vector<float> DoorOpen(int sampleRate);        // 扉を開ける(取っ手のカチャ + きしみ)
	std::vector<float> DoorLocked(int sampleRate);      // 鍵のかかった扉(取っ手がガチャガチャ)
	std::vector<float> LanternFlare(int sampleRate);     // ランタンの火が燃え上がる(ボッ + はためき + 芯のパチッ)
	std::vector<float> LanternGutter(int sampleRate);    // ランタンの火が揺らいで消える(ボボッ…フッ)
	std::vector<float> LanternBreak(int sampleRate);     // ランタンのガラスが割れて火が消える(ガシャッ + 枠のカラン + 破片 + フッ)
}
