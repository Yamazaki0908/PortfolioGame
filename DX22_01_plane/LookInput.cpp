#include "LookInput.h"

#include <cmath>

#include "input.h"

using DirectX::SimpleMath::Vector2;

namespace
{
	constexpr float kStickDeadZone = 0.2f; // 右スティックの小さなズレは無視する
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
	m_HasLast = false;
}

Vector2 LookInput::Update(HWND window, bool lockCursor, bool dragOnly,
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
		// 真ん中からどれだけ動いたかを読み、真ん中に戻す
		const POINT center = GetWindowCenter(window);
		POINT cursor{};
		GetCursorPos(&cursor);
		delta.x += static_cast<float>(cursor.x - center.x) * mouseSensitivity;
		delta.y += static_cast<float>(cursor.y - center.y) * mouseSensitivity;
		SetCursorPos(center.x, center.y);
	}

	if (!m_Locked)
	{
		// 右ボタンでドラッグしている間だけ、前のフレームからの動きで回す
		POINT cursor{};
		GetCursorPos(&cursor);
		const bool dragging = dragOnly && focused && Input::GetKeyPress(VK_RBUTTON);
		if (dragging && m_HasLast)
		{
			delta.x += static_cast<float>(cursor.x - m_Last.x) * mouseSensitivity;
			delta.y += static_cast<float>(cursor.y - m_Last.y) * mouseSensitivity;
		}
		m_Last = cursor;
		m_HasLast = true;
	}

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
