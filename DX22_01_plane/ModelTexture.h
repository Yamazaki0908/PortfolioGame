#pragma once

#include <filesystem>
#include <memory>
#include <ostream>

struct aiMaterial;
struct aiScene;
struct Texture;

// マテリアルの色のテクスチャ(Diffuse / BaseColor)を読み込む。
// StaticModel と SkinnedModel で共通。
//   - モデルファイルに埋め込まれたテクスチャ(Mixamo の FBX など)はメモリから読む
//   - 外のファイルを指しているときは、ファイル名だけを使ってモデルと同じフォルダから読む
//     (FBX には作った人の PC の絶対パスが入っていることがあるため)
// 読めたら true。何をしたかを log に書く。
bool LoadModelTexture(const aiScene* scene, const aiMaterial* material,
	const std::filesystem::path& modelDirectory,
	std::shared_ptr<Texture>& outTexture,
	std::ostream& log);

// 画像ファイル(PNG / JPG など)を 1 つ読み込む(パスを直接指定するとき用)
bool LoadTextureFile(const std::filesystem::path& path,
	std::shared_ptr<Texture>& outTexture,
	std::ostream& log);
