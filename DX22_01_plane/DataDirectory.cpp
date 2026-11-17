#include "DataDirectory.h"

#include <filesystem>
#include <string>

#include <Windows.h>

namespace
{
	namespace fs = std::filesystem;

	// このファイルがあるフォルダを「データのフォルダ」とみなす(どのモデルでも必ず使うシェーダー)
	const fs::path kMarker = fs::path("shader") / "staticModelVS.hlsl";
	// 親フォルダへさかのぼる回数の上限(x64\Debug から見てプロジェクトは 2 つ上)
	constexpr int kMaxParentLevels = 5;

	bool HasData(const fs::path& folder)
	{
		std::error_code error;
		return fs::exists(folder / kMarker, error);
	}

	// exe のフルパス(日本語のフォルダ名でも壊れないように wide 文字で取る)
	fs::path GetExePath()
	{
		std::wstring buffer(MAX_PATH, L'\0');
		for (;;)
		{
			const DWORD length = GetModuleFileNameW(nullptr, buffer.data(), static_cast<DWORD>(buffer.size()));
			if (length == 0)
			{
				return {};
			}
			if (length < buffer.size())
			{
				buffer.resize(length);
				return fs::path(buffer);
			}
			buffer.resize(buffer.size() * 2); // パスが長くて入りきらなかった
		}
	}

	// start から親へさかのぼって、データのフォルダを探す
	fs::path FindDataDirectory(fs::path start)
	{
		for (int level = 0; level <= kMaxParentLevels && !start.empty(); ++level)
		{
			if (HasData(start))
			{
				return start;
			}
			// ソリューションのフォルダから見ると、プロジェクトは DX22_01_plane フォルダの中
			if (HasData(start / "DX22_01_plane"))
			{
				return start / "DX22_01_plane";
			}
			const fs::path parent = start.parent_path();
			if (parent == start)
			{
				break; // ドライブの一番上まで来た
			}
			start = parent;
		}
		return {};
	}
}

bool UseDataDirectory()
{
	std::error_code error;

	// 1. 今の作業フォルダにあれば、そのまま使う(Visual Studio から実行したとき)
	if (HasData(fs::current_path(error)))
	{
		return true;
	}

	// 2. exe のあるフォルダから親へさかのぼって探す(exe を直接起動したとき)
	const fs::path exePath = GetExePath();
	const fs::path found = exePath.empty() ? fs::path() : FindDataDirectory(exePath.parent_path());
	if (!found.empty())
	{
		fs::current_path(found, error);
		if (!error)
		{
			return true;
		}
	}

	// 3. 見つからない: どこに何を置けばよいかを知らせる
	const std::wstring message =
		L"シェーダーと素材のフォルダ(shader / assets)が見つかりませんでした。\n\n"
		L"exe と同じフォルダか、その親フォルダに shader と assets を置いてください。\n\n"
		L"exe の場所: " + exePath.wstring();
	MessageBoxW(nullptr, message.c_str(), L"PortfolioGame", MB_OK | MB_ICONERROR);
	return false;
}
