#include "ModelTexture.h"

#include <WICTextureLoader.h>
#include <assimp/material.h>
#include <assimp/scene.h>

#include "Renderer.h"

bool LoadModelTexture(const aiScene* scene, const aiMaterial* material,
	const std::filesystem::path& modelDirectory,
	Microsoft::WRL::ComPtr<ID3D11ShaderResourceView>& outTexture,
	std::ostream& log)
{
	outTexture.Reset();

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
		const HRESULT hr = DirectX::CreateWICTextureFromMemory(
			Renderer::GetDevice(),
			reinterpret_cast<const uint8_t*>(embedded->pcData),
			embedded->mWidth,
			nullptr,
			outTexture.GetAddressOf());
		if (FAILED(hr))
		{
			outTexture.Reset();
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
	Microsoft::WRL::ComPtr<ID3D11ShaderResourceView>& outTexture,
	std::ostream& log)
{
	outTexture.Reset();
	// WIC は PNG / JPG などを読める Windows の機能
	const HRESULT hr = DirectX::CreateWICTextureFromFile(
		Renderer::GetDevice(),
		path.wstring().c_str(),
		nullptr,
		outTexture.GetAddressOf());
	if (FAILED(hr))
	{
		outTexture.Reset();
		log << "  texture load failed: " << path.string() << " HRESULT=0x" << std::hex
			<< static_cast<unsigned int>(hr) << std::dec << "\n";
		return false;
	}
	log << "  texture loaded: " << path.string() << "\n";
	return true;
}
