#pragma once

#include <d3d11.h>
#include <filesystem>
#include <ostream>
#include <wrl/client.h>

struct aiMaterial;
struct aiScene;

// マテリアルの色のテクスチャ(Diffuse / BaseColor)を読み込む。
// StaticModel と SkinnedModel で共通。
//   - モデルファイルに埋め込まれたテクスチャ(Mixamo の FBX など)はメモリから読む
//   - 外のファイルを指しているときは、ファイル名だけを使ってモデルと同じフォルダから読む
//     (FBX には作った人の PC の絶対パスが入っていることがあるため)
// 読めたら true。何をしたかを log に書く。
bool LoadModelTexture(const aiScene* scene, const aiMaterial* material,
	const std::filesystem::path& modelDirectory,
	Microsoft::WRL::ComPtr<ID3D11ShaderResourceView>& outTexture,
	std::ostream& log);

// 画像ファイル(PNG / JPG など)を 1 つ読み込む(パスを直接指定するとき用)
bool LoadTextureFile(const std::filesystem::path& path,
	Microsoft::WRL::ComPtr<ID3D11ShaderResourceView>& outTexture,
	std::ostream& log);
