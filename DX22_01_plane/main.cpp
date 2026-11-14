#include    "main.h"
#include    "Application.h"
#include    "DataDirectory.h"

//=======================================
//エントリーポイント
//=======================================
int main(void)
{
#if defined(DEBUG) || defined(_DEBUG)
	_CrtSetDbgFlag(_CRTDBG_ALLOC_MEM_DF | _CRTDBG_LEAK_CHECK_DF);
#endif//defined(DEBUG) || defined(_DEBUG)

	//FreeConsole();

	// exe を直接起動しても shader / assets を読めるように、データのフォルダを作業フォルダにする
	if (!UseDataDirectory())
	{
		return 1;
	}

	// アプリケーション実行
	Application app(SCREEN_WIDTH, SCREEN_HEIGHT);
	app.Run();

	return 0;
}