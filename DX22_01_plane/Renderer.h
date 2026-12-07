#pragma once
#define _CRT_SECURE_NO_WARNINGS
#include <d3d12.h>
#include <dxgi1_6.h>
#include <DirectXMath.h>
#include <SimpleMath.h>
#include <wrl/client.h>
#include <d3dcompiler.h>
#include <cstdint>
#include <memory>
#include <string>
#include <unordered_map>
#include <vector>

// 外部ライブラリ
#pragma comment(lib, "directxtk.lib")   // SimpleMath(数学)だけを使う
#pragma comment(lib, "d3d12.lib")
#pragma comment(lib, "dxgi.lib")
#pragma comment(lib, "d3dcompiler.lib")

// Direct3D 関係の簡単なマクロ
#define SAFE_RELEASE(p) { if( NULL != p ) { p->Release(); p = NULL; } }

// 3D 頂点データ(普通のモデル・箱・デバッグ描画で共通)
struct VERTEX_3D
{
	DirectX::SimpleMath::Vector3 position;
	DirectX::SimpleMath::Vector3 normal;
	DirectX::SimpleMath::Color color;
	DirectX::SimpleMath::Vector2 uv;
};

// ブレンドステート
enum EBlendState {
	BS_NONE = 0,     // 半透明なし
	BS_ALPHABLEND,   // 半透明
	BS_ADDITIVE,     // 加算合成
	BS_SUBTRACTION,  // 減算合成
	MAX_BLENDSTATE
};

// =============================================================================
// シェーダー(コンパイル済みのバイトコード)
//
// DirectX 12 では「シェーダーのオブジェクト」は作らない。バイトコードを持っておき、
// 描くときにパイプラインステート(PSO)の材料として渡す。id は PSO を探すときの目印。
// =============================================================================
struct VertexShader
{
	std::vector<uint8_t> code;
	std::vector<D3D12_INPUT_ELEMENT_DESC> layout; // 頂点の並び(SemanticName は文字列リテラルを指す)
	uint32_t id = 0;
	bool IsValid() const { return !code.empty(); }
};

struct PixelShader
{
	std::vector<uint8_t> code;
	uint32_t id = 0;
	bool IsValid() const { return !code.empty(); }
};

// =============================================================================
// テクスチャ
//
// GPU 上の画像(リソース)と、シェーダーから見るための SRV(シェーダーリソースビュー)の場所。
// SRV は Renderer が持つ 1 つの大きなディスクリプタヒープの中に置き、その場所を覚えておく。
// =============================================================================
struct Texture
{
	Microsoft::WRL::ComPtr<ID3D12Resource> resource;
	D3D12_GPU_DESCRIPTOR_HANDLE gpuHandle{};
	unsigned int width = 0;
	unsigned int height = 0;
};

// =============================================================================
// Renderer(DirectX 12)
//
// DirectX 11 では、デバイスコンテキストに「今のシェーダー・今の頂点バッファ…」を
// 設定して Draw を呼ぶだけで描けた。DirectX 12 では、そのぶんを自分で管理する:
//
//   - コマンドリスト  … 描く命令をためておく入れ物。最後にまとめて GPU に送る
//   - フェンス        … GPU がどこまで終わったかを CPU が知るための印(待ち合わせ)
//   - バリア          … 画像の使い方(表示用 ⇔ 描き込み用)が変わることを GPU に伝える
//   - ルートシグネチャ … シェーダーに何を渡すか(定数・テクスチャ)の一覧表
//   - PSO             … シェーダー・頂点の並び・ブレンド・深度などを 1 つにまとめた設定
//
// ほかのクラスからは、DirectX 11 のときとほぼ同じ感覚で使えるように、
// 「今の状態」を Renderer が覚えておき、Draw のときにまとめて GPU に設定する。
// 同時に GPU が処理できるフレームは kFrameCount 枚(CPU が次のフレームを作っている間に、
// GPU が前のフレームを描ける)。
// =============================================================================
class Renderer
{
public:
	static constexpr UINT kFrameCount = 2;
	static constexpr DXGI_FORMAT kBackBufferFormat = DXGI_FORMAT_R8G8B8A8_UNORM;
	// 深度は 32bit。光の筋(VolumetricLight)がシェーダーで読んで「壁までの距離」に戻すので、
	// 16bit だと遠くの距離が粗くなり、筋が段々に見えてしまう。
	// 画像そのものは「型なし」で作り、書き込むとき(DSV)は D32_FLOAT、読むとき(SRV)は R32_FLOAT として見る。
	static constexpr DXGI_FORMAT kDepthFormat = DXGI_FORMAT_D32_FLOAT;
	static constexpr DXGI_FORMAT kDepthResourceFormat = DXGI_FORMAT_R32_TYPELESS;
	static constexpr DXGI_FORMAT kDepthSrvFormat = DXGI_FORMAT_R32_FLOAT;

	static HRESULT Init();
	static void Uninit();
	static void DrawStart();
	static void DrawEnd();
	// GPU が今まで送った命令をすべて終えるまで待つ(リソースを捨てる前・終了前に呼ぶ)
	static void WaitForGpu();

	static HRESULT ResizeWindow(int width, int height);

	// ---- 描くときの状態(DirectX 11 の「セット」と同じ感覚で使う) ----
	static void SetDepthEnable(bool enable);   // false で深度の書き込みをしない(判定はする)
	static void SetDepthTest(bool enable);     // false で深度の判定もしない(画面全体に重ねるときなど)
	static void SetATCEnable(bool enable);     // 互換のため(今は通常のブレンドに戻すだけ)
	static void SetBlendState(int blendState);
	static void SetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY topology);
	static void SetShaders(const VertexShader* vertexShader, const PixelShader* pixelShader);
	static void SetPixelShader(const PixelShader* pixelShader);
	static void SetTexture(const Texture* texture); // null なら白い 1x1 の画像
	static void SetVertexBuffer(const D3D12_VERTEX_BUFFER_VIEW& view);
	static void SetIndexBuffer(const D3D12_INDEX_BUFFER_VIEW& view);

	// 定数バッファ: 値をそのフレーム用の置き場所にコピーし、次の Draw でシェーダーへ渡す
	static void SetVSConstants(UINT slot, const void* data, UINT size); // slot 0〜3(b0〜b3)
	static void SetPSConstants(UINT slot, const void* data, UINT size); // slot 0〜1(b0〜b1)

	// ---- 深度バッファを読む(画面全体に重ねる効果で使う) ----
	// BeginDepthRead で「書き込み用」から「読む用」に切り替え、GetDepthTexture を SetTexture に渡すと
	// シェーダーの t0 で読める。読み終わったら EndDepthRead で「書き込み用」に戻す。
	static void BeginDepthRead();
	static void EndDepthRead();
	static const Texture* GetDepthTexture() { return &m_DepthTexture; }

	// ---- 影(懐中電灯のシャドウマップ) ----
	// ライトの位置からライトの向きに、シーンの「深度だけ」を描いた画像。
	// ピクセルシェーダーでは t1 に入っていて、比べるためのサンプラーは s1。
	static constexpr UINT kShadowMapSize = 2048;
	// 影の画像へ描き始める。この間に描いたものは、カメラの行列(SetViewMatrix / SetProjectionMatrix)の
	// 代わりに lightView / lightProjection で描かれ、色は書かない(ピクセルシェーダーを使わない)。
	// そのため、各オブジェクトの Draw をそのまま呼ぶだけで、ライトから見た深度が描ける。
	static void BeginShadowPass(const DirectX::SimpleMath::Matrix& lightView,
		const DirectX::SimpleMath::Matrix& lightProjection);
	// 影の画像を「読む用」にして、描き先を画面に戻す
	static void EndShadowPass();
	static bool IsInShadowPass() { return m_InShadowPass; }

	static void SetWorldViewProjection2D();
	static void SetWorldMatrix(DirectX::SimpleMath::Matrix* worldMatrix);
	static void SetViewMatrix(DirectX::SimpleMath::Matrix* viewMatrix);
	static void SetProjectionMatrix(DirectX::SimpleMath::Matrix* projectionMatrix);

	static void Draw(UINT vertexCount, UINT startVertex = 0);
	static void DrawIndexed(UINT indexCount, UINT startIndex = 0, INT baseVertex = 0);

	// ---- 作る ----
	static HRESULT CompileShader(const char* szFileName, LPCSTR szEntryPoint, LPCSTR szShaderModel, void** ppShaderObject, int* pShaderObjectSize);
	static HRESULT CreateVertexShader(VertexShader& out, const D3D12_INPUT_ELEMENT_DESC* layout, unsigned int numElements, const char* fileName);
	static HRESULT CreatePixelShader(PixelShader& out, const char* fileName);

	// 中身が変わらないバッファ(頂点・インデックス)。GPU だけが読む速いメモリに置く
	static bool CreateStaticBuffer(const void* data, size_t byteSize, Microsoft::WRL::ComPtr<ID3D12Resource>& outBuffer);
	// このフレームだけ使うデータ(毎フレーム書き換える頂点・定数)をコピーし、GPU から見たアドレスを返す
	static D3D12_GPU_VIRTUAL_ADDRESS UploadTransient(const void* data, size_t byteSize, size_t alignment);

	// RGBA 8bit の画素からテクスチャを作る(srgb: 画像が sRGB の色として保存されているか)
	// generateMips: 縮小画像(ミップマップ)も作る。床や壁のように何回も繰り返して貼る画像は、
	//   遠くで模様がチラつかないように true にする。
	static bool CreateTextureRGBA8(unsigned int width, unsigned int height, const void* pixels, bool srgb,
		std::shared_ptr<Texture>& outTexture, bool generateMips = false);
	// PNG / JPG などを WIC で読み込む(ファイルから / メモリ上のファイルの中身から)
	static HRESULT CreateTextureFromFile(const wchar_t* path, std::shared_ptr<Texture>& outTexture,
		bool generateMips = false);
	static HRESULT CreateTextureFromMemory(const uint8_t* data, size_t size, std::shared_ptr<Texture>& outTexture);

	// ---- ImGui 用 ----
	static ID3D12Device* GetDevice() { return m_Device.Get(); }
	static ID3D12GraphicsCommandList* GetCommandList() { return m_CommandList.Get(); }
	static ID3D12DescriptorHeap* GetSrvHeap() { return m_SrvHeap.Get(); }
	static D3D12_CPU_DESCRIPTOR_HANDLE GetImGuiFontCpuHandle();
	static D3D12_GPU_DESCRIPTOR_HANDLE GetImGuiFontGpuHandle();

private:
	// ルートシグネチャの引数の番号(シェーダーのレジスタとの対応)
	enum RootParameter : UINT
	{
		RootVS_B0 = 0, // ワールド行列
		RootVS_B1,     // ビュー行列
		RootVS_B2,     // プロジェクション行列
		RootVS_B3,     // 骨の行列(スキンメッシュ)
		RootPS_B0,     // ライト
		RootPS_T0,     // テクスチャ(ディスクリプタテーブル)
		RootPS_B1,     // 効果ごとの設定(光の筋など)
		RootPS_T1,     // 影の画像(ディスクリプタテーブル)
		RootParameterCount
	};
	static constexpr UINT kVSConstantSlots = 4;
	static constexpr UINT kPSConstantSlots = 2;
	static constexpr UINT kSrvHeapSize = 1024;       // テクスチャの SRV を置ける数
	static constexpr UINT kImGuiFontSrvIndex = 0;    // ImGui のフォント用
	static constexpr UINT kDepthSrvIndex = 1;        // 深度バッファを読むための SRV(画面の大きさが変わったら作り直す)
	static constexpr UINT kShadowSrvIndex = 2;       // 影の画像を読むための SRV
	static constexpr UINT kFirstFreeSrvIndex = 3;
	static constexpr UINT kMainDsvIndex = 0;         // DSV ヒープの中の場所: 画面の深度
	static constexpr UINT kShadowDsvIndex = 1;       //                         影の画像
	static constexpr size_t kUploadRingSize = 32 * 1024 * 1024; // 1 フレームで使える一時データの量

	// PSO を探すための鍵(同じ組み合わせなら作った PSO を使い回す)
	struct PipelineKey
	{
		uint32_t vertexShader = 0;
		uint32_t pixelShader = 0;
		uint8_t blend = 0;
		uint8_t depthWrite = 1;
		uint8_t depthTest = 1;
		uint8_t topologyType = 0;
		uint8_t shadowPass = 0; // 1 = 影の画像に深度だけを描く PSO
		bool operator==(const PipelineKey& other) const
		{
			return vertexShader == other.vertexShader && pixelShader == other.pixelShader &&
				blend == other.blend && depthWrite == other.depthWrite && depthTest == other.depthTest &&
				topologyType == other.topologyType && shadowPass == other.shadowPass;
		}
	};
	struct PipelineKeyHash
	{
		size_t operator()(const PipelineKey& key) const
		{
			return (static_cast<size_t>(key.vertexShader) << 40) ^ (static_cast<size_t>(key.pixelShader) << 16) ^
				(static_cast<size_t>(key.blend) << 8) ^ (static_cast<size_t>(key.depthWrite) << 4) ^
				(static_cast<size_t>(key.depthTest) << 3) ^ (static_cast<size_t>(key.shadowPass) << 2) ^ key.topologyType;
		}
	};

	static HRESULT CreateDevice();
	static HRESULT CreateSwapChain();
	static HRESULT CreateFrameResources();   // バックバッファの RTV と深度バッファ
	static void ReleaseFrameResources();
	static HRESULT CreateRootSignature();
	static HRESULT CreateShadowMap();        // 影の画像(大きさは画面と関係ないので 1 回だけ作る)
	static D3D12_CPU_DESCRIPTOR_HANDLE GetMainRtv();
	static D3D12_CPU_DESCRIPTOR_HANDLE GetDsv(UINT index);
	static HRESULT CreateUploadRing();
	static void UpdateViewport(int width, int height);
	static ID3D12PipelineState* GetPipelineState();
	static bool ApplyDrawState();
	static void Transition(ID3D12Resource* resource, D3D12_RESOURCE_STATES before, D3D12_RESOURCE_STATES after);
	// Debug ビルドだけ: デバッグレイヤーがためた警告・エラーをコンソールと「出力」ウィンドウに出す
	static void ReportDebugMessages();
	static UINT AllocateSrvIndex();
	// GPU の速いメモリにデータを置く: CPU から見える一時的なメモリにコピーし、GPU にコピーさせて待つ
	// テクスチャのときの data は、ミップ 0, 1, 2 … の画素を隙間なく順に並べたもの
	static bool UploadImmediately(ID3D12Resource* destination, const void* data, size_t byteSize,
		D3D12_RESOURCE_STATES finalState, bool isTexture);

	// ---- デバイスと表示 ----
	static Microsoft::WRL::ComPtr<IDXGIFactory6> m_Factory;
	static Microsoft::WRL::ComPtr<ID3D12Device> m_Device;
	static Microsoft::WRL::ComPtr<ID3D12CommandQueue> m_CommandQueue;
	static Microsoft::WRL::ComPtr<IDXGISwapChain3> m_SwapChain;
	static Microsoft::WRL::ComPtr<ID3D12Resource> m_BackBuffers[kFrameCount];
	static Microsoft::WRL::ComPtr<ID3D12Resource> m_DepthBuffer;
	static Texture m_DepthTexture;  // 深度バッファを「読む用」に見るときの SRV
	static bool m_DepthReading;     // 今、深度バッファが「読む用」になっているか
	static Microsoft::WRL::ComPtr<ID3D12Resource> m_ShadowMap;
	static D3D12_GPU_DESCRIPTOR_HANDLE m_ShadowSrv;
	static bool m_InShadowPass;     // 今、影の画像へ描いているか
	static UINT m_DsvDescriptorSize;
	static Microsoft::WRL::ComPtr<ID3D12DescriptorHeap> m_RtvHeap;
	static Microsoft::WRL::ComPtr<ID3D12DescriptorHeap> m_DsvHeap;
	static Microsoft::WRL::ComPtr<ID3D12DescriptorHeap> m_SrvHeap;
	static UINT m_RtvDescriptorSize;
	static UINT m_SrvDescriptorSize;
	static UINT m_NextSrvIndex;
	static D3D12_VIEWPORT m_Viewport;
	static D3D12_RECT m_ScissorRect;

	// ---- フレームごとの命令と待ち合わせ ----
	static Microsoft::WRL::ComPtr<ID3D12CommandAllocator> m_CommandAllocators[kFrameCount];
	static Microsoft::WRL::ComPtr<ID3D12GraphicsCommandList> m_CommandList;
	static Microsoft::WRL::ComPtr<ID3D12Fence> m_Fence;
	static UINT64 m_FenceValues[kFrameCount];
	static UINT64 m_NextFenceValue;
	static HANDLE m_FenceEvent;
	static UINT m_FrameIndex;
	static bool m_Recording;

	// ---- 一時データの置き場所(リングバッファ。kFrameCount 枚ぶんを 1 つにまとめて持つ) ----
	static Microsoft::WRL::ComPtr<ID3D12Resource> m_UploadRing;
	static uint8_t* m_UploadRingCpu;
	static D3D12_GPU_VIRTUAL_ADDRESS m_UploadRingGpu;
	static size_t m_UploadRingOffset;
	static bool m_UploadRingOverflowReported;

	// ---- パイプライン ----
	static Microsoft::WRL::ComPtr<ID3D12RootSignature> m_RootSignature;
	static std::unordered_map<PipelineKey, Microsoft::WRL::ComPtr<ID3D12PipelineState>, PipelineKeyHash> m_Pipelines;
	static uint32_t m_NextShaderId;
	static std::shared_ptr<Texture> m_WhiteTexture;

	// ---- 今の描く状態 ----
	static const VertexShader* m_CurrentVS;
	static const PixelShader* m_CurrentPS;
	static int m_CurrentBlend;
	static bool m_CurrentDepthWrite;
	static bool m_CurrentDepthTest;
	static D3D_PRIMITIVE_TOPOLOGY m_CurrentTopology;
	static D3D12_GPU_VIRTUAL_ADDRESS m_VSConstants[kVSConstantSlots];
	static D3D12_GPU_VIRTUAL_ADDRESS m_PSConstants[kPSConstantSlots];
	static D3D12_GPU_DESCRIPTOR_HANDLE m_CurrentTexture;
	static D3D12_VERTEX_BUFFER_VIEW m_CurrentVertexBuffer;
	static D3D12_INDEX_BUFFER_VIEW m_CurrentIndexBuffer;
	static ID3D12PipelineState* m_BoundPipeline;
	static D3D_PRIMITIVE_TOPOLOGY m_BoundTopology;
};
