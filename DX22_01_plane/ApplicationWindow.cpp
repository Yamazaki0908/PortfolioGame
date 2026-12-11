#include "Application.h"
#include "Renderer.h"
#include "LookInput.h"
#include "imgui.h"
#include "imgui_impl_win32.h"

extern IMGUI_IMPL_API LRESULT ImGui_ImplWin32_WndProcHandler(HWND hWnd, UINT msg, WPARAM wParam, LPARAM lParam);

//-----------------------------------------------------------------------------
// ウィンドウプロシージャ
//-----------------------------------------------------------------------------
LRESULT CALLBACK Application::WndProc(HWND hWnd, UINT uMsg, WPARAM wParam, LPARAM lParam)
{
    static bool isFullscreen = false;
    static bool isMessageBoxShowed = false;

    // ImGuiが入力を使う場合は、ゲーム側の処理より先に渡す
    if (ImGui::GetCurrentContext() != nullptr &&
        ImGui_ImplWin32_WndProcHandler(hWnd, uMsg, wParam, lParam))
    {
        return true;
    }

    switch (uMsg)
    {
    case WM_DESTROY:// ウィンドウ破棄のメッセージ
        PostQuitMessage(0);// 「WM_QUIT」メッセージを送る　→　アプリ終了
        break;

    case WM_CLOSE:  // 「x」ボタンが押されたら
    {
        // すでに確認中なら、ダイアログを重ねて出さない
        if (isMessageBoxShowed) { break; }

        // ダイアログへのフォーカス移動で最小化されないようにする
        isMessageBoxShowed = true;
        int res = MessageBoxA(hWnd, "終了しますか？", "確認", MB_OKCANCEL);
        if (res == IDOK) {
            DestroyWindow(hWnd);  // 「WM_DESTROY」メッセージを送る
        }
        isMessageBoxShowed = false;
    }
    break;

    case WM_KEYDOWN: //キー入力があったメッセージ
        if (LOWORD(wParam) == VK_ESCAPE)
        { //入力されたキーがESCAPEなら
            PostMessage(hWnd, WM_CLOSE, wParam, lParam);//「WM_CLOSE」を送る
        }

        else if (LOWORD(wParam) == VK_F11)
        {
            isFullscreen = !isFullscreen;
            if (isFullscreen) {
                //フルスクリーンに切り替え
                //g_pSwapChain->SetFullscreenState(TRUE, NULL);
                //ShowWindow(hWnd, SW_MAXIMIZE);

                // 疑似フルスクリーンモードに変更
                SetWindowLongPtr(hWnd, GWL_STYLE, WS_POPUP | WS_MINIMIZEBOX); // ウィンドウ枠を削除
                // ディスプレイ解像度を取得
                int screenWidth = GetSystemMetrics(SM_CXSCREEN);
                int screenHeight = GetSystemMetrics(SM_CYSCREEN);
                SetWindowPos(hWnd, HWND_TOP, 0, 0, screenWidth, screenHeight, SWP_FRAMECHANGED | SWP_SHOWWINDOW);
            }
            else {
                //ウィンドウモードに戻す
                //g_pSwapChain->SetFullscreenState(FALSE, NULL);
                //ShowWindow(hWnd, SW_RESTORE);

                // 通常ウィンドウに戻す
                SetWindowLongPtr(hWnd, GWL_STYLE, WS_OVERLAPPEDWINDOW); // ウィンドウ枠を戻す
                SetWindowPos(hWnd, HWND_TOP, 100, 100, m_Width, m_Height, SWP_FRAMECHANGED | SWP_SHOWWINDOW);
            }
        }
        break;

    case WM_INPUT: // マウスの生の入力(視点を回す量)
        LookInput::HandleRawInput(lParam);
        return DefWindowProc(hWnd, uMsg, wParam, lParam); // 後片付けは Windows に任せる

    case WM_ACTIVATE:
        if (wParam == WA_INACTIVE) {
            // フルスクリーン表示かつメッセージボックス非表示なら
            if (isFullscreen && !isMessageBoxShowed)
            {
                // ウインドウを最小化する（タスク切替時に背後に残る問題対策）
                ShowWindow(hWnd, SW_MINIMIZE);
            }
        }
        // 標準挙動を実行
        return DefWindowProc(hWnd, uMsg, wParam, lParam);

    case WM_SIZE: //ウィンドウサイズに変更があったメッセージ

        if (wParam != SIZE_MINIMIZED)
        {
            int width = LOWORD(lParam); //横幅
            int height = HIWORD(lParam); //縦幅
            Renderer::ResizeWindow(width, height);
        }
        break;

    default:
        // 受け取ったメッセージに対してデフォルトの処理を実行
        return DefWindowProc(hWnd, uMsg, wParam, lParam);
        break;
    }

    return 0;
}
