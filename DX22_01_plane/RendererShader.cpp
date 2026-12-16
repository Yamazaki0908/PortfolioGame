#include "Renderer.h"

#include <cstdio>
#include <clocale>
#include <cstring>
#include <string>
#include <unordered_map>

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

	// 一度用意したシェーダーを覚えておく表。
	// 箱や家具はオブジェクトごとに同じシェーダーを頼むので、毎回コンパイルすると起動が何十秒も遅くなる。
	// 同じものは覚えておいた結果(バイトコードと id)をそのまま渡す。id が同じになるので、PSO も共通になる
	std::unordered_map<std::string, VertexShader> g_VertexShaderCache;
	std::unordered_map<std::string, PixelShader> g_PixelShaderCache;

	// 頂点シェーダーは、同じファイルでも頂点の並びが違えば別の物として覚える
	std::string MakeVertexShaderKey(const char* fileName, const D3D12_INPUT_ELEMENT_DESC* layout, unsigned int numElements)
	{
		std::string key = fileName;
		for (unsigned int i = 0; i < numElements; ++i)
		{
			const D3D12_INPUT_ELEMENT_DESC& element = layout[i];
			key += '|';
			key += element.SemanticName != nullptr ? element.SemanticName : "";
			key += std::to_string(element.SemanticIndex) + ',' +
				std::to_string(static_cast<int>(element.Format)) + ',' +
				std::to_string(element.InputSlot) + ',' +
				std::to_string(element.AlignedByteOffset) + ',' +
				std::to_string(static_cast<int>(element.InputSlotClass)) + ',' +
				std::to_string(element.InstanceDataStepRate);
		}
		return key;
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
	const std::string key = MakeVertexShaderKey(fileName, layout, numElements);
	const auto cached = g_VertexShaderCache.find(key);
	if (cached != g_VertexShaderCache.end())
	{
		out = cached->second;
		return S_OK;
	}

	void* object = nullptr;
	int size = 0;
	HRESULT hr = CompileShader(fileName, "main", "vs_5_0", &object, &size);
	if (FAILED(hr)) return E_FAIL;
	TakeBytecode(object, size, out.code);
	out.layout.assign(layout, layout + numElements);
	out.id = m_NextShaderId++;
	g_VertexShaderCache.emplace(key, out); // 失敗したときは覚えない(次に頼まれたらもう一度試す)
	return S_OK;
}

//--------------------------------------------------------------------------------------
// ピクセルシェーダーを用意する
//--------------------------------------------------------------------------------------
HRESULT Renderer::CreatePixelShader(PixelShader& out, const char* fileName)
{
	const auto cached = g_PixelShaderCache.find(fileName);
	if (cached != g_PixelShaderCache.end())
	{
		out = cached->second;
		return S_OK;
	}

	void* object = nullptr;
	int size = 0;
	HRESULT hr = CompileShader(fileName, "main", "ps_5_0", &object, &size);
	if (FAILED(hr)) return hr;
	TakeBytecode(object, size, out.code);
	out.id = m_NextShaderId++;
	g_PixelShaderCache.emplace(fileName, out);
	return S_OK;
}
