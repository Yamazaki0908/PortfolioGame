#pragma once

#include <Windows.h>

#include <SimpleMath.h>

// =============================================================================
// 視点を回す入力(マウスと右スティック)
//
// マウス:
//   - 遊んでいる間は、マウスカーソルを画面の真ん中に固定して隠し、
//     動かした分だけ視点を回す(よくある 3D アクションと同じ操作。クリックはいらない)。
//     毎フレーム、真ん中からどれだけ動いたかを読んで、真ん中に戻している。
//   - デバッグ画面(ImGui)を触りたいときは、Game 側で Tab キーを押すとカーソルが出る
//     (lockCursor が false になる)。そのあいだはマウスで視点は回らない。
//   - ウィンドウが手前にないとき(別のアプリを触っているとき)は何もしない。
// 右スティック: 倒した量に比例して回す(カーソルの状態に関係なく使える)。
//
// カーソルを隠すのは、このウィンドウの上だけ(ウィンドウクラスのカーソルを消す)。
// ESC の確認ダイアログなど、ほかのウィンドウではいつもどおり矢印が出る。
// =============================================================================
class LookInput
{
public:
	// このフレームに回す量(x = 左右、y = 上下。ラジアン。y は + で下を向く)を返す。
	// lockCursor: カーソルを固定して隠し、マウスで視点を回すか
	DirectX::SimpleMath::Vector2 Update(HWND window, bool lockCursor,
		float mouseSensitivity, float stickSpeed, float deltaTime);

	// カーソルの固定をやめて、元の矢印に戻す(終了時など)
	void Unlock(HWND window);

	bool IsLocked() const { return m_Locked; }

private:
	void Lock(HWND window);
	POINT GetWindowCenter(HWND window) const;

	bool m_Locked = false;
};
