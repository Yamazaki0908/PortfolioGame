#include <chrono>
#include <thread>
#include <objbase.h>
#include "Application.h"
#include "Game.h"

const auto ClassName = TEXT("PortfolioGame");     //ウィンドウクラス名
const auto WindowName = TEXT("PortfolioGame");    //ウィンドウ名

HINSTANCE  Application::m_hInst;   // インスタンスハンドル
HWND       Application::m_hWnd;    // ウィンドウハンドル
uint32_t   Application::m_Width;   // ウィンドウの横幅
uint32_t   Application::m_Height;  // ウィンドウの縦幅

//-----------------------------------------------------------------------------
// コンストラクタ
//-----------------------------------------------------------------------------
Application::Application(uint32_t width, uint32_t height)
{ 
    m_Height = height;
    m_Width = width;

    timeBeginPeriod(1); //タイマー精度を1ミリ秒に設定
}

//-----------------------------------------------------------------------------
// デストラクタ
//-----------------------------------------------------------------------------
Application::~Application()
{ 
    timeEndPeriod(1); // タイマー精度を元に戻す
}

//-----------------------------------------------------------------------------
// 実行
//-----------------------------------------------------------------------------
void Application::Run()
{
    // WIC texture loading requires COM on this thread.
    const HRESULT comResult = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    if (FAILED(comResult) && comResult != RPC_E_CHANGED_MODE)
    {
        OutputDebugStringA("COM initialization failed; texture loading may fail.\n");
    }

    //初期化
    bool okfg = InitApp();
    if (okfg) { MainLoop(); }

    UninitApp(); // 終了処理

    if (SUCCEEDED(comResult))
    {
        CoUninitialize();
    }
}

//-----------------------------------------------------------------------------
// 初期化処理
//-----------------------------------------------------------------------------
bool Application::InitApp()
{
    // インスタンスハンドルを取得
    auto hInst = GetModuleHandle(nullptr);
    if (hInst == nullptr)
    {
        return false;
    }

    // ウィンドウの設定
    WNDCLASSEX wc = {};
    wc.cbSize = sizeof(WNDCLASSEX);
    wc.style = CS_HREDRAW | CS_VREDRAW;
    wc.lpfnWndProc = WndProc;
    wc.hIcon = LoadIcon(hInst, IDI_APPLICATION);
    wc.hCursor = LoadCursor(hInst, IDC_ARROW);
    wc.hbrBackground = GetSysColorBrush(COLOR_BACKGROUND);
    wc.lpszMenuName = nullptr;
    wc.lpszClassName = ClassName;
    wc.hIconSm = LoadIcon(hInst, IDI_APPLICATION);

    // ウィンドウの登録
    if (!RegisterClassEx(&wc))
    {
        return false;
    }

    // インスタンスハンドル設定
    m_hInst = hInst;

    // ウィンドウのサイズを設定
    RECT rc = {};
    rc.right = static_cast<LONG>(m_Width);
    rc.bottom = static_cast<LONG>(m_Height);

    // ウィンドウサイズを調整
    auto style = WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU;
    AdjustWindowRect(&rc, style, FALSE);

    // ウィンドウを生成
    m_hWnd = CreateWindowEx(
        0,
        //        WS_EX_TOPMOST,
        ClassName,
        WindowName,
        style,
        CW_USEDEFAULT,
        CW_USEDEFAULT,
        rc.right - rc.left,
        rc.bottom - rc.top,
        nullptr,
        nullptr,
        m_hInst,
        nullptr);

    if (m_hWnd == nullptr)
    {
        return false;
    }

    // タイトルバーには作品名を出す。プロジェクトは MultiByte 設定なので、日本語は Unicode 版の関数で渡す
    // (CreateWindowEx に渡すと、UTF-8 の文字列がシステムの文字コードとして読まれて文字化けする)
    SetWindowTextW(m_hWnd, L"灯ノ館");

    // ウィンドウを表示
    ShowWindow(m_hWnd, SW_SHOWNORMAL);

    // ウィンドウを更新
    UpdateWindow(m_hWnd);

    // ウィンドウにフォーカスを設定
    SetFocus(m_hWnd);

    // 正常終了
    return true;

}

//-----------------------------------------------------------------------------
// 終了処理
//-----------------------------------------------------------------------------
void Application::UninitApp()
{
    // ウィンドウの登録を解除
    if (m_hInst != nullptr)
    {
        UnregisterClass(ClassName, m_hInst);
    }

    m_hInst = nullptr;
    m_hWnd = nullptr;
}

//-----------------------------------------------------------------------------
// メインループ
//-----------------------------------------------------------------------------
void Application::MainLoop()
{
    MSG msg = {};

    // ゲームオブジェクト
    Game game;

    // ゲーム初期化処理
    if (!game.Init())
    {
        MessageBoxA(m_hWnd, "ゲームの初期化に失敗しました。", "エラー", MB_OK | MB_ICONERROR);
        game.Uninit();
        return;
    }
    
    // FPS計測用変数
   int fpsCounter = 0;
   long long oldTick = GetTickCount64(); // 前回計測時の時間
   long long nowTick = oldTick; // 今回計測時の時間

   // FPS固定用変数
   LARGE_INTEGER liWork; // workがつく変数は作業用変数
   long long frequency;// どれくらい細かく時間をカウントできるか
   QueryPerformanceFrequency(&liWork);
   frequency = liWork.QuadPart;
   // 時間（単位：カウント）取得
   QueryPerformanceCounter(&liWork);
   long long oldCount = liWork.QuadPart;// 前回計測時の時間
   long long nowCount = oldCount;// 今回計測時の時間


   // ゲームループ
   while (1)
   {
       // 新たにメッセージがあれば
       if (PeekMessage(&msg, NULL, 0, 0, PM_REMOVE))
       {
           // ウィンドウプロシージャにメッセージを送る
           TranslateMessage(&msg);
           DispatchMessage(&msg);

           // 「WM_QUIT」メッセージを受け取ったらループを抜ける
           if (msg.message == WM_QUIT) {
               break;
           }
       }
        else
       {
           QueryPerformanceCounter(&liWork);// 現在時間を取得
           nowCount = liWork.QuadPart;
           // 1/60秒が経過したか？
           if (nowCount >= oldCount + frequency / 60) {

               // ゲーム更新
               game.Update();

               // ゲーム描画
               game.Draw();

               fpsCounter++; // ゲーム処理を実行したら＋１する
               oldCount = nowCount;
           }
        }
    }

   // ゲーム終了処理
   game.Uninit();
}
