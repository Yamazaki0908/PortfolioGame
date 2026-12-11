#include "LookInput.h"

#include <cmath>

#include "input.h"

using DirectX::SimpleMath::Vector2;

namespace
{
	constexpr float kStickDeadZone = 0.2f; // 右スティックの小さなズレは無視する

	// WM_INPUT で受け取った、マウスが動いた量の合計(次の Update で使って 0 に戻す)
	long g_RawMouseX = 0;
	long g_RawMouseY = 0;
}

void LookInput::HandleRawInput(LPARAM lParam)
{
	RAWINPUT raw{};
	UINT size = sizeof(raw);
	if (GetRawInputData(reinterpret_cast<HRAWINPUT>(lParam), RID_INPUT, &raw, &size,
		sizeof(RAWINPUTHEADER)) == static_cast<UINT>(-1))
	{
		return;
	}
	// 普通のマウスは「前回からどれだけ動いたか」を送ってくる。
	// ペンタブレットなどの「位置」を送ってくるものは使わない
	if (raw.header.dwType == RIM_TYPEMOUSE && (raw.data.mouse.usFlags & MOUSE_MOVE_ABSOLUTE) == 0)
	{
		g_RawMouseX += raw.data.mouse.lLastX;
		g_RawMouseY += raw.data.mouse.lLastY;
	}
}

POINT LookInput::GetWindowCenter(HWND window) const
{
	RECT client{};
	GetClientRect(window, &client);
	POINT center{ (client.left + client.right) / 2, (client.top + client.bottom) / 2 };
	ClientToScreen(window, &center); // ウィンドウの中の座標 → 画面全体の座標
	return center;
}

void LookInput::Lock(HWND window)
{
	// このウィンドウの上ではカーソルを出さない
	SetClassLongPtr(window, GCLP_HCURSOR, 0);
	SetCursor(nullptr);
	const POINT center = GetWindowCenter(window);
	SetCursorPos(center.x, center.y);
	// マウスの生の入力を、このウィンドウが手前にある間だけ受け取る(1 回だけ登録すればよい)
	if (!m_RawRegistered)
	{
		RAWINPUTDEVICE device{};
		device.usUsagePage = 0x01; // 一般的な入力機器
		device.usUsage = 0x02;     // マウス
		device.dwFlags = 0;
		device.hwndTarget = window;
		m_RawRegistered = RegisterRawInputDevices(&device, 1, sizeof(device)) != FALSE;
	}
	g_RawMouseX = 0;
	g_RawMouseY = 0;
	m_Locked = true;
}

void LookInput::Unlock(HWND window)
{
	if (!m_Locked)
	{
		return;
	}
	// 矢印のカーソルに戻す
	HCURSOR arrow = LoadCursor(nullptr, IDC_ARROW);
	SetClassLongPtr(window, GCLP_HCURSOR, reinterpret_cast<LONG_PTR>(arrow));
	SetCursor(arrow);
	m_Locked = false;
}

Vector2 LookInput::Update(HWND window, bool lockCursor,
	float mouseSensitivity, float stickSpeed, float deltaTime)
{
	Vector2 delta(0.0f, 0.0f);
	const bool focused = window != nullptr && GetForegroundWindow() == window;

	// ---- マウス ----
	const bool wantLock = lockCursor && focused;
	if (wantLock && !m_Locked)
	{
		Lock(window); // 固定し始めたフレームは、まだ動いた量を数えない
	}
	else if (!wantLock && m_Locked)
	{
		Unlock(window);
	}
	else if (m_Locked)
	{
		// 生の入力があればそれを使う(マウスの加速がかからない)。なければ真ん中からどれだけ動いたかを読む。
		// どちらでも、カーソルは真ん中に戻す(クリックでウィンドウの外を触らないように)
		const POINT center = GetWindowCenter(window);
		if (m_RawRegistered)
		{
			delta.x += static_cast<float>(g_RawMouseX) * mouseSensitivity;
			delta.y += static_cast<float>(g_RawMouseY) * mouseSensitivity;
		}
		else
		{
			POINT cursor{};
			GetCursorPos(&cursor);
			delta.x += static_cast<float>(cursor.x - center.x) * mouseSensitivity;
			delta.y += static_cast<float>(cursor.y - center.y) * mouseSensitivity;
		}
		SetCursorPos(center.x, center.y);
	}
	// 使った分(固定していない間に動いた分も)は捨てる。固定し直した瞬間に視点が飛ばないように
	g_RawMouseX = 0;
	g_RawMouseY = 0;

	// ---- 右スティック ----
	const DirectX::XMFLOAT2 stick = Input::GetRightAnalogStick();
	if (std::fabs(stick.x) > kStickDeadZone)
	{
		delta.x += stick.x * stickSpeed * deltaTime;
	}
	if (std::fabs(stick.y) > kStickDeadZone)
	{
		delta.y -= stick.y * stickSpeed * deltaTime; // 上に倒すと見上げる
	}
	return delta;
}
