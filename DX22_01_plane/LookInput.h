#pragma once

#include <Windows.h>

#include <SimpleMath.h>

// =============================================================================
// 視点を回す入力(マウスと右スティック)
//
// マウス:
//   - 遊んでいる間は、マウスカーソルを画面の真ん中に固定して隠し、
//     動かした分だけ視点を回す(よくある 3D アクションと同じ操作。クリックはいらない)。
//     マウスが動いた量は、Windows の「生の入力」(Raw Input)で受け取る。カーソルの位置の差だと
//     Windows の「ポインターの精度を高める」(マウスの加速)がかかり、ゆっくり動かすと少ししか回らず、
//     速く動かすと大きく回りすぎて、同じだけ手を動かしても毎回違う角度になってしまうため。
//     (生の入力が使えない環境では、カーソルの位置の差で回す)。カーソルは毎フレーム真ん中に戻す。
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

	// ウィンドウプロシージャの WM_INPUT から呼ぶ。マウスが動いた量(生の値)をためておく
	static void HandleRawInput(LPARAM lParam);

private:
	void Lock(HWND window);
	POINT GetWindowCenter(HWND window) const;

	bool m_Locked = false;
	bool m_RawRegistered = false; // 生の入力を受け取れるようにできたか
};
