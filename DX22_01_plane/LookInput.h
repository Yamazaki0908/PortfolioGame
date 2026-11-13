#pragma once

#include <Windows.h>

#include <SimpleMath.h>

// =============================================================================
// 視点を回す入力(マウスと右スティック)
//
// マウス:
//   - 遊んでいる間(デバッグ画面なし)は、マウスカーソルを画面の真ん中に固定して隠し、
//     動かした分だけ視点を回す(よくある 3D アクションと同じ操作)。
//     毎フレーム、真ん中からどれだけ動いたかを読んで、真ん中に戻している。
//   - デバッグ画面を出している間は ImGui を触れるようにカーソルを自由にし、
//     右ボタンを押しながら動かしたときだけ回す。
//   - ウィンドウが手前にないとき(別のアプリを触っているとき)は何もしない。
// 右スティック: 倒した量に比例して回す。
//
// カーソルを隠すのは、このウィンドウの上だけ(ウィンドウクラスのカーソルを消す)。
// ESC の確認ダイアログなど、ほかのウィンドウではいつもどおり矢印が出る。
// =============================================================================
class LookInput
{
public:
	// このフレームに回す量(x = 左右、y = 上下。ラジアン。y は + で下を向く)を返す。
	// lockCursor: カーソルを固定して隠すか / dragOnly: 右ボタンを押している間だけ回すか
	DirectX::SimpleMath::Vector2 Update(HWND window, bool lockCursor, bool dragOnly,
		float mouseSensitivity, float stickSpeed, float deltaTime);

	// カーソルの固定をやめて、元の矢印に戻す(終了時など)
	void Unlock(HWND window);

	bool IsLocked() const { return m_Locked; }

private:
	void Lock(HWND window);
	POINT GetWindowCenter(HWND window) const;

	bool m_Locked = false;
	bool m_HasLast = false;
	POINT m_Last{ 0, 0 }; // 前のフレームのカーソル位置(ドラッグ用)
};
