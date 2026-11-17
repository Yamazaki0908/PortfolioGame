#include "Renderer.h"

#include <cstdio>
#include <clocale>
#include <cstring>

HRESULT Renderer::CompileShader(const char* szFileName, LPCSTR szEntryPoint, LPCSTR szShaderModel, void** ppShaderObject, int* pShaderObjectSize)
{
	//拡張子csoのファイル名を作成
	char csoFileName[256];
	const char* dot = strrchr(szFileName, '.');  // 最後の '.' を探す
	if (dot) {
		int basenameLen = (int)(dot - szFileName);
		strncpy(csoFileName, szFileName, basenameLen); // 拡張子がある場合は拡張子を除いたファイル名をコピー
		csoFileName[basenameLen] = '\0';   // 終端文字を追加
	}
	else {
		strcpy(csoFileName, szFileName);   // 拡張子がない場合はそのままコピー
	}
	strcat(csoFileName, ".cso");// ".cso" 拡張子を付加

	//csoファイルがあれば開く
	FILE* fp;
	int ret = fopen_s(&fp, csoFileName, "rb");
	if (ret == 0)
	{
		// ファイルサイズを取得
		fseek(fp, 0, SEEK_END);
		int size = ftell(fp);
		fseek(fp, 0, SEEK_SET);

		// バイナリデータを読み込み用にメモリ確保
		unsigned char* byteArray = new unsigned char[size];
		fread(byteArray, size, 1, fp);
		fclose(fp);

		// 呼び出し元にポインタとサイズを渡す
		*ppShaderObject = byteArray;
		*pShaderObjectSize = size;
	}
	//csoファイルがなければhlslファイルをコンパイルする
	else
	{
		HRESULT hr = S_OK;
		WCHAR	filename[512];
		size_t 	wLen = 0;
		int err = 0;

		// 文字コードを Shift-JIS → UTF-16 に変換
		setlocale(LC_ALL, "japanese");  // ロケールを設定（Windows特有）
		err = mbstowcs_s(&wLen, filename, 512, szFileName, _TRUNCATE);

		// シェーダーコンパイルオプションを設定
		DWORD dwShaderFlags = D3DCOMPILE_ENABLE_STRICTNESS;
#if defined( DEBUG ) || defined( _DEBUG )
		dwShaderFlags |= D3DCOMPILE_DEBUG; // デバッグビルドの場合はデバッグ情報も含める
#endif

		// コンパイル結果およびエラー情報格納用のBlob
		ID3DBlob* pErrorBlob = nullptr;
		ID3DBlob* pBlob = nullptr;

		// HLSLファイルをコンパイル
		hr = D3DCompileFromFile(
			filename,							// ファイル名
			nullptr,							// マクロ定義なし
			D3D_COMPILE_STANDARD_FILE_INCLUDE,	// #include 対応
			szEntryPoint,						// エントリーポイント名
			szShaderModel,						// シェーダーモデル
			dwShaderFlags,						// コンパイルフラグ
			0,									// エフェクトフラグ
			&pBlob,								// 成功時のコンパイル結果
			&pErrorBlob);						// コンパイルエラー出力

		// コンパイル失敗時のエラーメッセージを表示
		if (FAILED(hr))
		{
			if (pErrorBlob != nullptr) {
				MessageBoxA(NULL, (char*)pErrorBlob->GetBufferPointer(), "Error", MB_OK);
			}
			SAFE_RELEASE(pErrorBlob);
			SAFE_RELEASE(pBlob);
			return E_FAIL;
		}

		// エラーブロブがあれば解放
		if (pErrorBlob) pErrorBlob->Release();

		// コンパイル成功時のバイナリデータをコピーして呼び出し元に渡す
		*pShaderObjectSize = (int)(pBlob)->GetBufferSize();
		unsigned char* byteArray = new unsigned char[*pShaderObjectSize];
		memcpy(byteArray, pBlob->GetBufferPointer(), *pShaderObjectSize);
		*ppShaderObject = byteArray;
		SAFE_RELEASE(pBlob);
	}

	return S_OK;
}

namespace
{
	// CompileShader が new[] で返したバイトコードを vector に移す
	void TakeBytecode(void* object, int size, std::vector<uint8_t>& out)
	{
		const uint8_t* bytes = static_cast<const uint8_t*>(object);
		out.assign(bytes, bytes + size);
		delete[] static_cast<unsigned char*>(object);
	}
}

//--------------------------------------------------------------------------------------
// 頂点シェーダーを用意する
// DirectX 12 ではシェーダーのオブジェクトを作らず、バイトコードと頂点の並びを覚えておくだけ。
// 実際に GPU が使う形(PSO)は、描くときに Renderer がまとめて作る。
//--------------------------------------------------------------------------------------
HRESULT Renderer::CreateVertexShader(VertexShader& out, const D3D12_INPUT_ELEMENT_DESC* layout,
	unsigned int numElements, const char* fileName)
{
	void* object = nullptr;
	int size = 0;
	HRESULT hr = CompileShader(fileName, "main", "vs_5_0", &object, &size);
	if (FAILED(hr)) return E_FAIL;
	TakeBytecode(object, size, out.code);
	out.layout.assign(layout, layout + numElements);
	out.id = m_NextShaderId++;
	return S_OK;
}

//--------------------------------------------------------------------------------------
// ピクセルシェーダーを用意する
//--------------------------------------------------------------------------------------
HRESULT Renderer::CreatePixelShader(PixelShader& out, const char* fileName)
{
	void* object = nullptr;
	int size = 0;
	HRESULT hr = CompileShader(fileName, "main", "ps_5_0", &object, &size);
	if (FAILED(hr)) return hr;
	TakeBytecode(object, size, out.code);
	out.id = m_NextShaderId++;
	return S_OK;
}
