#include "ModelTexture.h"

#include <map>
#include <string>

#include <assimp/material.h>
#include <assimp/scene.h>

#include "Renderer.h"

bool LoadModelTexture(const aiScene* scene, const aiMaterial* material,
	const std::filesystem::path& modelDirectory,
	std::shared_ptr<Texture>& outTexture,
	std::ostream& log)
{
	outTexture.reset();

	// 古い形式は DIFFUSE、新しい形式(PBR)は BASE_COLOR に色のテクスチャが入っている
	aiString textureName;
	aiReturn result = material->GetTexture(aiTextureType_DIFFUSE, 0, &textureName);
	if (result != AI_SUCCESS)
	{
		result = material->GetTexture(aiTextureType_BASE_COLOR, 0, &textureName);
	}
	if (result != AI_SUCCESS || textureName.length == 0)
	{
		log << "  no color texture\n";
		return false;
	}

	// ---- モデルファイルに埋め込まれたテクスチャ ----
	// 名前が "*0" のような番号のときと、ファイル名のときがあるが、どちらも GetEmbeddedTexture で探せる。
	const aiTexture* embedded = scene->GetEmbeddedTexture(textureName.C_Str());
	if (embedded != nullptr)
	{
		if (embedded->mHeight != 0)
		{
			// mHeight が 0 でないのは、圧縮されていない生の画素データ(めったにない。今は未対応)
			log << "  embedded texture is uncompressed (not supported)\n";
			return false;
		}
		// mHeight が 0 なら、pcData は PNG / JPG などのファイルの中身そのもの(大きさは mWidth バイト)。
		// ファイルから読むときと同じ WIC で、メモリから読み込める。
		const HRESULT hr = Renderer::CreateTextureFromMemory(
			reinterpret_cast<const uint8_t*>(embedded->pcData),
			embedded->mWidth,
			outTexture);
		if (FAILED(hr))
		{
			outTexture.reset();
			log << "  embedded texture load failed HRESULT=0x" << std::hex
				<< static_cast<unsigned int>(hr) << std::dec << "\n";
			return false;
		}
		log << "  embedded texture loaded\n";
		return true;
	}

	// ---- 外のファイル ----
	// FBX には、モデルを作った人の PC の絶対パス(C:\Users\... など)が入っていることがある。
	// そのままでは見つからないので、ファイル名だけを取り出してモデルと同じフォルダから読む。
	return LoadTextureFile(modelDirectory / std::filesystem::path(textureName.C_Str()).filename(),
		outTexture, log);
}

bool LoadTextureFile(const std::filesystem::path& path,
	std::shared_ptr<Texture>& outTexture,
	std::ostream& log)
{
	outTexture.reset();

	// 同じ画像は 1 回だけ読み込み、モデルどうし・マテリアルどうしで共有する
	// (ランタンは 1 個で同じ画像を 3 つのマテリアルに使い、館に何個も置くので、毎回読むと遅く、メモリも食う)。
	// weak_ptr で覚えておくので、使うモデルが全部なくなれば画像も解放される。
	// "a/b.png" と "a\b.png" が別物にならないよう、区切りなどをそろえた形を鍵にする
	static std::map<std::wstring, std::weak_ptr<Texture>> cache;
	const std::wstring key = path.lexically_normal().wstring();
	if (std::shared_ptr<Texture> cached = cache[key].lock())
	{
		outTexture = cached;
		log << "  texture shared: " << path.string() << "\n";
		return true;
	}

	// WIC は PNG / JPG などを読める Windows の機能
	const HRESULT hr = Renderer::CreateTextureFromFile(path.wstring().c_str(), outTexture);
	if (FAILED(hr))
	{
		outTexture.reset();
		log << "  texture load failed: " << path.string() << " HRESULT=0x" << std::hex
			<< static_cast<unsigned int>(hr) << std::dec << "\n";
		return false;
	}
	cache[key] = outTexture;
	log << "  texture loaded: " << path.string() << "\n";
	return true;
}
