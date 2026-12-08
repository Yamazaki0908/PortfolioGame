#include "Stage.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <string>
#include <system_error>

#include "BoxObject.h"
#include "Scene.h"
#include "WaypointGraph.h"

using DirectX::SimpleMath::Color;
using DirectX::SimpleMath::Vector2;
using DirectX::SimpleMath::Vector3;

namespace
{
	constexpr float kWallHeight = 4.5f;    // 壁の高さ = 部屋の高さ(天井はない。固定カメラが上から見るため)
	constexpr float kWallHalf = 0.2f;      // 壁の厚さの半分(厚さ 0.4)
	constexpr float kDoorHeight = 2.8f;    // 出入口の高さ(上に「まぐさ」の壁が乗る)
	constexpr float kCameraHeight = 7.0f;  // 部屋の固定カメラの高さ(壁より上から見下ろす)
	constexpr float kCrouchOpening = 1.2f; // しゃがまないと通れない開口部の高さ
	constexpr float kTakeKeyDistance = 1.4f;  // この距離まで近づくと鍵を拾える
	constexpr float kUseDoorDistance = 1.8f;  // この距離まで近づくと扉を調べられる
	constexpr float kShotMargin = 0.4f;       // カメラを切り替えるまでの余裕(行ったり来たりでチカチカしない)

	// 色(暗い館。懐中電灯で照らすと見える明るさ)
	const Color kWallColor(0.50f, 0.48f, 0.52f, 1.0f);
	const Color kFloorColor(0.34f, 0.30f, 0.27f, 1.0f);
	const Color kWoodColor(0.55f, 0.38f, 0.24f, 1.0f);
	const Color kShelfColor(0.42f, 0.32f, 0.22f, 1.0f);
	const Color kDoorColor(0.45f, 0.28f, 0.18f, 1.0f);
	const Color kExitDoorColor(0.60f, 0.16f, 0.12f, 1.0f);
	// 鍵は 1 より大きい色にして、暗がりでもぼんやり光って見えるようにする
	// (シェーダーで「色 × 明るさ」になるので、環境光だけでもうっすら見える)
	const Color kKeyColor(4.0f, 3.2f, 1.0f, 1.0f);

	// 表面の種類ごとのテクスチャ(Stage::Material の順)。
	// file: assets/texture/stage/ の中の名前(拡張子なし。.jpg → .png の順に探す)
	// plainColor: テクスチャがないときにこの種類で使う基本の色。テクスチャを貼るときは
	//   「箱の色 ÷ plainColor」を掛ける。基本の色の箱はテクスチャそのままの色になり、
	//   棚・扉・出口の赤い扉のように色を変えてある箱は、その分だけ色味が付く。
	// tileSize: テクスチャ 1 枚を何メートルに貼るか(小さいほど模様が細かくなる)
	struct MaterialInfo
	{
		const wchar_t* file;
		Color plainColor;
		float tileSize;
	};
	const MaterialInfo kMaterials[] =
	{
		{ nullptr,  Color(1.0f, 1.0f, 1.0f, 1.0f), 1.0f }, // None
		{ L"floor", kFloorColor, 2.0f },                   // Floor
		{ L"wall",  kWallColor,  2.0f },                   // Wall
		{ L"wood",  kWoodColor,  1.0f },                   // Wood
	};
	constexpr const wchar_t* kStageTextureFolder = L"assets/texture/stage/";

	float HorizontalDistance(const Vector3& a, const Vector3& b)
	{
		return Vector2(b.x - a.x, b.z - a.z).Length();
	}
}

// =============================================================================
// 組み立ての道具
// =============================================================================

BoxObject* Stage::AddBox(const Vector3& min, const Vector3& max, const Color& color,
	Material material, bool collide)
{
	AABB bounds;
	bounds.min = min;
	bounds.max = max;

	const int index = static_cast<int>(material);
	const Color& plain = kMaterials[index].plainColor;
	BoxTexture texture;
	texture.path = m_TexturePaths[index];
	texture.tileSize = kMaterials[index].tileSize;
	texture.tint = Color(color.R() / plain.R(), color.G() / plain.G(), color.B() / plain.B(), color.A());
	return m_Scene->AddObject<BoxObject>(bounds, color, m_Lighting,
		collide ? m_Collision : nullptr, texture);
}

void Stage::AddWallX(float z, float x0, float x1, const std::vector<Gap>& gaps,
	float openingHeight)
{
	// 端から順に、開口部の手前までを壁にし、開口部の上には高さ openingHeight から上の壁を乗せる
	float cursor = x0;
	for (const Gap& gap : gaps)
	{
		if (gap.first > cursor)
		{
			AddBox(Vector3(cursor, 0.0f, z - kWallHalf), Vector3(gap.first, kWallHeight, z + kWallHalf), kWallColor, Material::Wall);
		}
		AddBox(Vector3(gap.first, openingHeight, z - kWallHalf), Vector3(gap.second, kWallHeight, z + kWallHalf), kWallColor, Material::Wall);
		cursor = gap.second;
	}
	if (x1 > cursor)
	{
		AddBox(Vector3(cursor, 0.0f, z - kWallHalf), Vector3(x1, kWallHeight, z + kWallHalf), kWallColor, Material::Wall);
	}
}

void Stage::AddWallZ(float x, float z0, float z1, const std::vector<Gap>& gaps,
	float openingHeight)
{
	// AddWallX の向きを変えたもの
	float cursor = z0;
	for (const Gap& gap : gaps)
	{
		if (gap.first > cursor)
		{
			AddBox(Vector3(x - kWallHalf, 0.0f, cursor), Vector3(x + kWallHalf, kWallHeight, gap.first), kWallColor, Material::Wall);
		}
		AddBox(Vector3(x - kWallHalf, openingHeight, gap.first), Vector3(x + kWallHalf, kWallHeight, gap.second), kWallColor, Material::Wall);
		cursor = gap.second;
	}
	if (z1 > cursor)
	{
		AddBox(Vector3(x - kWallHalf, 0.0f, cursor), Vector3(x + kWallHalf, kWallHeight, z1), kWallColor, Material::Wall);
	}
}

void Stage::AddDoor(const char* name, float x0, float x1, float z, int requiredKey, bool isExit,
	const Color& color)
{
	// 東西の壁の開口部(x0〜x1)をふさぐ扉。壁より少し薄くして、壁の中に収める。
	Door door;
	door.name = name;
	door.requiredKey = requiredKey;
	door.isExit = isExit;
	door.box = AddBox(Vector3(x0, 0.0f, z - 0.15f), Vector3(x1, kDoorHeight, z + 0.15f), color, Material::Wood);
	door.center = Vector3((x0 + x1) * 0.5f, 0.0f, z);
	m_Doors.push_back(door);
}

void Stage::AddKey(int id, const Vector3& position)
{
	// 鍵は小さな光る箱。拾うものなので当たり判定は付けない。
	KeyItem key;
	key.id = id;
	key.position = position;
	key.box = AddBox(position + Vector3(-0.15f, 0.0f, -0.15f),
		position + Vector3(0.15f, 0.25f, 0.15f), kKeyColor, Material::None, false);
	m_Keys.push_back(key);
}

// =============================================================================
// ステージを組み立てる
// =============================================================================

void Stage::Build(Scene& scene, SceneLighting* lighting,
	CollisionWorld& collision, WaypointGraph& waypoints)
{
	m_Scene = &scene;
	m_Lighting = lighting;
	m_Collision = &collision;

	// ---- 表面のテクスチャ画像を探す(無いものは色だけで描く) ----
	static_assert(sizeof(kMaterials) / sizeof(kMaterials[0]) == static_cast<size_t>(Material::Count),
		"kMaterials must have one entry per Stage::Material");
	for (int i = 0; i < static_cast<int>(Material::Count); ++i)
	{
		m_TexturePaths[i].clear();
		if (kMaterials[i].file == nullptr)
		{
			continue;
		}
		for (const wchar_t* extension : { L".jpg", L".png" })
		{
			const std::wstring path = std::wstring(kStageTextureFolder) + kMaterials[i].file + extension;
			std::error_code error;
			if (std::filesystem::exists(path, error))
			{
				m_TexturePaths[i] = path;
				break;
			}
		}
		// 見つかったかどうかをコンソールに出す(画像を置いたのに色だけのときの確認用)
		std::printf("Stage texture %ls: %ls\n", kMaterials[i].file,
			m_TexturePaths[i].empty() ? L"not found (.jpg/.png), using plain color" : m_TexturePaths[i].c_str());
	}

	// ---- 床(部屋ごとに 1 枚。上の面が y = 0) ----
	AddBox(Vector3(-12.0f, -0.2f, -12.0f), Vector3(-2.0f, 0.0f, -4.0f), kFloorColor, Material::Floor); // 玄関
	AddBox(Vector3(-2.0f, -0.2f, -12.0f), Vector3(12.0f, 0.0f, -4.0f), kFloorColor, Material::Floor);  // 倉庫
	AddBox(Vector3(12.0f, -0.2f, -12.0f), Vector3(20.0f, 0.0f, -4.0f), kFloorColor, Material::Floor);  // 食堂
	AddBox(Vector3(20.0f, -0.2f, -12.0f), Vector3(26.0f, 0.0f, -4.0f), kFloorColor, Material::Floor);  // 台所
	AddBox(Vector3(-12.0f, -0.2f, -4.0f), Vector3(26.0f, 0.0f, 0.0f), kFloorColor, Material::Floor);   // 廊下
	AddBox(Vector3(-12.0f, -0.2f, 0.0f), Vector3(0.0f, 0.0f, 10.0f), kFloorColor, Material::Floor);    // 書斎
	AddBox(Vector3(0.0f, -0.2f, 0.0f), Vector3(12.0f, 0.0f, 10.0f), kFloorColor, Material::Floor);     // 出口ホール
	AddBox(Vector3(12.0f, -0.2f, 0.0f), Vector3(19.0f, 0.0f, 10.0f), kFloorColor, Material::Floor);    // 寝室
	AddBox(Vector3(19.0f, -0.2f, 0.0f), Vector3(26.0f, 0.0f, 10.0f), kFloorColor, Material::Floor);    // 礼拝堂

	// ---- 外周の壁 ----
	AddWallX(-12.0f, -12.2f, 26.2f, {}, kDoorHeight);                // 南
	AddWallX(10.0f, -12.2f, 26.2f, { { 5.0f, 7.0f } }, kDoorHeight); // 北(出口の扉の所を開ける)
	AddWallZ(-12.0f, -12.0f, 10.0f, {}, kDoorHeight);                // 西
	AddWallZ(26.0f, -12.0f, 10.0f, {}, kDoorHeight);                 // 東

	// ---- 部屋の間の壁(開口部 = 出入口) ----
	// 南の部屋(玄関・倉庫・食堂・台所)と廊下の間: 玄関・倉庫・台所に 1 つずつ(食堂は廊下に出られない)
	AddWallX(-4.0f, -12.0f, 26.0f, { { -9.0f, -7.0f }, { 6.0f, 8.0f }, { 23.0f, 25.0f } }, kDoorHeight);
	// 廊下と北の部屋の間: 書斎の扉(鍵つき)、出口ホール、寝室、礼拝堂の扉(鍵つき)
	AddWallX(0.0f, -12.0f, 26.0f, { { -5.0f, -3.0f }, { 8.0f, 10.0f }, { 13.0f, 15.0f }, { 22.0f, 24.0f } }, kDoorHeight);
	// 玄関 と 倉庫 の間
	AddWallZ(-2.0f, -12.0f, -4.0f, { { -9.0f, -7.0f } }, kDoorHeight);
	// 倉庫 と 食堂 の間
	AddWallZ(12.0f, -12.0f, -4.0f, { { -7.0f, -5.0f } }, kDoorHeight);
	// 食堂 と 台所 の間
	AddWallZ(20.0f, -12.0f, -4.0f, { { -9.0f, -7.0f } }, kDoorHeight);
	// 書斎 と 出口ホール の間(つながっていない)
	AddWallZ(0.0f, 0.0f, 10.0f, {}, kDoorHeight);
	// 出口ホール と 寝室 の間
	AddWallZ(12.0f, 0.0f, 10.0f, { { 6.5f, 8.5f } }, kDoorHeight);
	// 寝室 と 礼拝堂 の間(つながっていない)
	AddWallZ(19.0f, 0.0f, 10.0f, {}, kDoorHeight);

	// ---- 扉(この順番が m_Doors の番号。GetObjective で使う) ----
	AddDoor(u8"書斎の扉", -5.0f, -3.0f, 0.0f, KeyStorage, false, kDoorColor);
	AddDoor(u8"礼拝堂の扉", 22.0f, 24.0f, 0.0f, KeyChapel, false, kDoorColor);
	AddDoor(u8"出口の扉", 5.0f, 7.0f, 10.0f, KeyExit, true, kExitDoorColor);

	// ---- 玄関(R1): スタート地点。低い戸棚の裏にしゃがんで隠れられる ----
	AddBox(Vector3(-11.8f, 0.0f, -8.0f), Vector3(-10.6f, 1.0f, -6.0f), kWoodColor, Material::Wood); // 戸棚(高さ 1.0)
	AddBox(Vector3(-5.5f, 0.0f, -11.6f), Vector3(-3.5f, 0.8f, -10.6f), kWoodColor, Material::Wood); // テーブル

	// ---- 倉庫(R2): 棚と木箱。南東の奥は、しゃがまないと入れない小部屋 ----
	AddBox(Vector3(1.0f, 0.0f, -11.8f), Vector3(5.0f, 2.6f, -11.2f), kShelfColor, Material::Wood);  // 南の壁ぎわの棚
	AddBox(Vector3(1.0f, 0.0f, -6.2f), Vector3(5.0f, 2.6f, -5.6f), kShelfColor, Material::Wood);    // 北側の棚
	AddBox(Vector3(8.0f, 0.0f, -7.2f), Vector3(9.0f, 0.9f, -6.2f), kWoodColor, Material::Wood);     // 木箱
	AddBox(Vector3(-1.6f, 0.0f, -11.8f), Vector3(-0.6f, 0.9f, -10.8f), kWoodColor, Material::Wood); // 木箱(玄関の出入口のそば)
	// 奥の小部屋: 西側の仕切りと、北側の仕切り(真ん中が高さ 1.2 の低い開口部)
	AddWallZ(9.5f, -12.0f, -9.5f, {}, kDoorHeight);
	AddWallX(-9.5f, 9.3f, 12.0f, { { 10.2f, 11.4f } }, kCrouchOpening);
	AddKey(KeyStorage, Vector3(10.9f, 0.0f, -10.9f));

	// ---- 廊下(R3): 敵がよく通る。東西に長い。低い木箱とベンチ ----
	AddBox(Vector3(-1.0f, 0.0f, -3.8f), Vector3(0.0f, 0.9f, -3.1f), kWoodColor, Material::Wood);
	AddBox(Vector3(17.0f, 0.0f, -3.8f), Vector3(18.5f, 0.5f, -3.3f), kWoodColor, Material::Wood);   // ベンチ

	// ---- 書斎(R4): 本棚・机・柱。机の上に礼拝堂の鍵 ----
	AddBox(Vector3(-11.8f, 0.0f, 2.0f), Vector3(-11.2f, 3.2f, 8.0f), kShelfColor, Material::Wood); // 本棚
	AddBox(Vector3(-7.0f, 0.0f, 6.0f), Vector3(-5.0f, 0.8f, 7.0f), kWoodColor, Material::Wood);    // 机
	AddBox(Vector3(-3.0f, 0.0f, 4.0f), Vector3(-2.0f, kWallHeight, 5.0f), kWallColor, Material::Wall); // 柱
	AddKey(KeyChapel, Vector3(-6.0f, 0.8f, 6.5f));

	// ---- 出口ホール(R5): 柱が 2 本。北の赤い扉が出口。東は寝室へ抜けられる ----
	AddBox(Vector3(3.0f, 0.0f, 3.0f), Vector3(4.0f, kWallHeight, 4.0f), kWallColor, Material::Wall);
	AddBox(Vector3(8.0f, 0.0f, 6.0f), Vector3(9.0f, kWallHeight, 7.0f), kWallColor, Material::Wall);

	// ---- 食堂(R6): 長いテーブルのまわりを回って敵をまける。倉庫と台所につながる ----
	AddBox(Vector3(14.0f, 0.0f, -9.6f), Vector3(18.0f, 0.8f, -8.6f), kWoodColor, Material::Wood);   // 長いテーブル
	AddBox(Vector3(12.4f, 0.0f, -11.8f), Vector3(13.2f, 2.4f, -11.0f), kShelfColor, Material::Wood); // 食器棚

	// ---- 台所(R7): 調理台の島と、東の壁ぎわの流し台。北から廊下へ出られる ----
	AddBox(Vector3(22.0f, 0.0f, -10.4f), Vector3(23.5f, 0.9f, -9.0f), kWoodColor, Material::Wood);  // 調理台(島)
	AddBox(Vector3(25.2f, 0.0f, -11.6f), Vector3(25.8f, 0.9f, -7.0f), kWoodColor, Material::Wood);  // 流し台
	AddBox(Vector3(25.2f, 0.0f, -6.0f), Vector3(25.8f, 2.4f, -4.4f), kShelfColor, Material::Wood);  // 背の高い戸棚

	// ---- 寝室(R8): ベッドの陰にしゃがんで隠れられる。西は出口ホールへ抜けられる ----
	AddBox(Vector3(16.0f, 0.0f, 6.0f), Vector3(18.6f, 0.6f, 9.6f), kWoodColor, Material::Wood);    // ベッド
	AddBox(Vector3(18.0f, 0.0f, 0.6f), Vector3(18.75f, 2.4f, 2.6f), kShelfColor, Material::Wood);  // 洋服だんす
	AddBox(Vector3(13.0f, 0.0f, 9.2f), Vector3(14.5f, 1.0f, 9.8f), kWoodColor, Material::Wood);    // 化粧台

	// ---- 礼拝堂(R9): 鍵のかかった奥の部屋。並んだ長椅子の先、祭壇の上に出口の鍵 ----
	AddBox(Vector3(21.5f, 0.0f, 8.6f), Vector3(23.5f, 1.0f, 9.6f), kWoodColor, Material::Wood);    // 祭壇
	for (float z : { 2.6f, 4.4f, 6.2f })
	{
		AddBox(Vector3(20.6f, 0.0f, z), Vector3(21.8f, 0.5f, z + 0.5f), kWoodColor, Material::Wood); // 長椅子(西)
		AddBox(Vector3(24.2f, 0.0f, z), Vector3(25.2f, 0.5f, z + 0.5f), kWoodColor, Material::Wood); // 長椅子(東)
	}
	AddKey(KeyExit, Vector3(22.5f, 1.0f, 9.1f));

	// ---- 部屋ごとの固定カメラ ----
	// 部屋の角の高い所から、部屋の中心あたりを見下ろす。廊下は長いので 3 つに分ける。
	// (並び順 = デバッグ用ワープの番号)
	const float h = kCameraHeight;
	m_Shots =
	{
		//          名前              minX    maxX    minZ    maxZ      位置                           見る点                     追う割合
		{ u8"玄関",       -12.0f, -2.0f, -12.0f, -4.0f, Vector3(-2.6f, h, -4.6f), Vector3(-8.0f, 0.0f, -9.0f), 0.3f },
		{ u8"倉庫",        -2.0f, 12.0f, -12.0f, -4.0f, Vector3(-1.4f, h, -4.6f), Vector3(6.5f, 0.0f, -9.0f), 0.4f },
		{ u8"廊下(西)",  -12.0f,  0.0f,  -4.0f,  0.0f, Vector3(-0.5f, h - 1.0f, -0.6f), Vector3(-8.0f, 0.0f, -2.6f), 0.2f },
		{ u8"廊下(中)",    0.0f, 12.0f,  -4.0f,  0.0f, Vector3(0.5f, h - 1.0f, -0.6f), Vector3(8.0f, 0.0f, -2.6f), 0.2f },
		{ u8"廊下(東)",   12.0f, 26.0f,  -4.0f,  0.0f, Vector3(12.5f, h - 1.0f, -0.6f), Vector3(20.0f, 0.0f, -2.6f), 0.2f },
		{ u8"書斎",       -12.0f,  0.0f,   0.0f, 10.0f, Vector3(-0.8f, h, 0.8f), Vector3(-7.0f, 0.0f, 6.0f), 0.3f },
		{ u8"出口ホール",   0.0f, 12.0f,   0.0f, 10.0f, Vector3(11.2f, h, 0.8f), Vector3(5.0f, 0.0f, 6.0f), 0.3f },
		{ u8"食堂",        12.0f, 20.0f, -12.0f, -4.0f, Vector3(12.6f, h, -4.6f), Vector3(16.5f, 0.0f, -8.5f), 0.3f },
		{ u8"台所",        20.0f, 26.0f, -12.0f, -4.0f, Vector3(20.6f, h, -4.6f), Vector3(23.5f, 0.0f, -8.5f), 0.3f },
		{ u8"寝室",        12.0f, 19.0f,   0.0f, 10.0f, Vector3(12.6f, h, 0.6f), Vector3(16.0f, 0.0f, 6.0f), 0.3f },
		{ u8"礼拝堂",      19.0f, 26.0f,   0.0f, 10.0f, Vector3(25.4f, h, 0.6f), Vector3(22.0f, 0.0f, 6.0f), 0.3f },
	};

	// ---- 敵のウェイポイント(出入口の両側に 1 つずつ置くのがコツ) ----
	const Vector3 points[] =
	{
		// 玄関
		{ -8.0f, 0.0f, -5.3f }, { -7.0f, 0.0f, -8.0f }, { -3.2f, 0.0f, -8.0f },
		// 倉庫
		{ -0.8f, 0.0f, -8.0f }, { 3.0f, 0.0f, -8.5f }, { 6.5f, 0.0f, -8.5f },
		{ 7.0f, 0.0f, -5.2f }, { 10.7f, 0.0f, -8.5f }, { 10.0f, 0.0f, -5.0f },
		// 廊下
		{ -10.5f, 0.0f, -2.0f }, { -8.0f, 0.0f, -2.0f }, { -4.0f, 0.0f, -2.0f }, { 0.0f, 0.0f, -2.0f },
		{ 4.0f, 0.0f, -2.0f }, { 7.0f, 0.0f, -2.0f }, { 9.0f, 0.0f, -2.0f }, { 10.5f, 0.0f, -2.0f },
		{ 12.0f, 0.0f, -2.0f }, { 14.0f, 0.0f, -2.0f }, { 17.0f, 0.0f, -2.0f }, { 20.0f, 0.0f, -2.0f },
		{ 23.0f, 0.0f, -2.0f }, { 24.5f, 0.0f, -2.0f },
		// 書斎(扉が開くまではつながらない)
		{ -4.0f, 0.0f, 1.6f }, { -4.0f, 0.0f, 4.8f }, { -8.0f, 0.0f, 4.0f }, { -9.0f, 0.0f, 8.5f }, { -3.0f, 0.0f, 8.5f },
		// 出口ホール
		{ 9.0f, 0.0f, 1.6f }, { 9.0f, 0.0f, 4.5f }, { 5.0f, 0.0f, 5.5f }, { 2.0f, 0.0f, 8.5f }, { 6.0f, 0.0f, 8.5f },
		{ 10.6f, 0.0f, 7.5f },
		// 食堂(テーブルのまわりを 1 周できる)
		{ 13.4f, 0.0f, -6.0f }, { 16.0f, 0.0f, -6.5f }, { 19.0f, 0.0f, -6.0f }, { 19.0f, 0.0f, -8.0f },
		{ 19.0f, 0.0f, -10.6f }, { 14.2f, 0.0f, -10.6f },
		// 台所
		{ 21.0f, 0.0f, -8.0f }, { 21.5f, 0.0f, -6.0f }, { 24.0f, 0.0f, -5.4f }, { 24.5f, 0.0f, -7.5f },
		{ 24.0f, 0.0f, -11.2f }, { 21.0f, 0.0f, -11.2f },
		// 寝室
		{ 14.0f, 0.0f, 1.6f }, { 14.0f, 0.0f, 5.0f }, { 13.4f, 0.0f, 7.5f }, { 17.0f, 0.0f, 4.5f }, { 15.0f, 0.0f, 8.5f },
		// 礼拝堂(扉が開くまでは廊下とつながらない)
		{ 23.0f, 0.0f, 1.6f }, { 23.0f, 0.0f, 4.2f }, { 23.0f, 0.0f, 6.2f }, { 23.0f, 0.0f, 8.0f },
		{ 20.0f, 0.0f, 7.9f }, { 20.0f, 0.0f, 1.6f },
	};
	for (const Vector3& point : points)
	{
		waypoints.AddNode(point);
	}

	// ---- スタート位置と巡回ルート ----
	// 玄関の真ん中あたり(後ろに三人称カメラが入る余裕を空けておく)
	m_PlayerSpawn = Vector3(-7.0f, 0.0f, -7.5f);
	m_EnemySpawns.clear();
	{
		// 1 体目: 廊下の真ん中から。廊下の西端 → 東寄り → 出口ホール → 倉庫 をぐるぐる回る
		EnemySpawn enemy;
		enemy.position = Vector3(2.0f, 0.0f, -2.0f);
		enemy.patrolRoute =
		{
			Vector3(-10.5f, 0.0f, -2.0f),
			Vector3(10.5f, 0.0f, -2.0f),
			Vector3(5.0f, 0.0f, 5.5f),
			Vector3(3.0f, 0.0f, -8.5f),
		};
		m_EnemySpawns.push_back(enemy);
	}
	{
		// 2 体目: 東側を回る。食堂 → 台所 → 廊下の東端 → 寝室 → 廊下
		EnemySpawn enemy;
		enemy.position = Vector3(16.0f, 0.0f, -6.5f);
		enemy.patrolRoute =
		{
			Vector3(14.2f, 0.0f, -10.6f),
			Vector3(24.0f, 0.0f, -11.2f),
			Vector3(24.5f, 0.0f, -2.0f),
			Vector3(17.0f, 0.0f, 4.5f),
			Vector3(14.0f, 0.0f, -2.0f),
		};
		m_EnemySpawns.push_back(enemy);
	}
	{
		// 3 体目: 鍵のかかった礼拝堂の中で、出口の鍵を守っている(扉を開けると出てくる)
		EnemySpawn enemy;
		enemy.position = Vector3(23.0f, 0.0f, 6.2f);
		enemy.patrolRoute =
		{
			Vector3(23.0f, 0.0f, 8.0f),
			Vector3(20.0f, 0.0f, 7.9f),
			Vector3(20.0f, 0.0f, 1.6f),
			Vector3(23.0f, 0.0f, 4.2f),
		};
		m_EnemySpawns.push_back(enemy);
	}

	m_Scene = nullptr;
	m_Lighting = nullptr;
	m_Collision = nullptr;
}

void Stage::Reset(CollisionWorld& collision)
{
	for (Door& door : m_Doors)
	{
		door.open = false;
		door.box->SetVisible(true);
		collision.SetBoxEnabled(door.box->GetColliderIndex(), true);
	}
	for (KeyItem& key : m_Keys)
	{
		key.taken = false;
		key.box->SetVisible(true);
	}
}

// =============================================================================
// 調べる(鍵を拾う・扉を開ける)
// =============================================================================

Stage::Action Stage::FindAction(const Vector3& playerPosition, unsigned int keys) const
{
	Action best;
	float bestDistance = 1.0e9f;

	// 拾える鍵
	for (int i = 0; i < static_cast<int>(m_Keys.size()); ++i)
	{
		const KeyItem& key = m_Keys[i];
		const float distance = HorizontalDistance(playerPosition, key.position);
		if (!key.taken && distance <= kTakeKeyDistance && distance < bestDistance)
		{
			bestDistance = distance;
			best.type = ActionType::TakeKey;
			best.index = i;
			best.prompt = u8"E / A ボタン: 鍵を拾う";
		}
	}

	// 閉じている扉
	for (int i = 0; i < static_cast<int>(m_Doors.size()); ++i)
	{
		const Door& door = m_Doors[i];
		const float distance = HorizontalDistance(playerPosition, door.center);
		if (door.open || distance > kUseDoorDistance || distance >= bestDistance)
		{
			continue;
		}
		bestDistance = distance;
		best.index = i;
		const bool hasKey = door.requiredKey < 0 || (keys & (1u << door.requiredKey)) != 0;
		if (!hasKey)
		{
			best.type = ActionType::Locked;
			best.prompt = u8"鍵がかかっている";
		}
		else if (door.isExit)
		{
			best.type = ActionType::Escape;
			best.prompt = u8"E / A ボタン: 扉を開けて脱出する";
		}
		else
		{
			best.type = ActionType::OpenDoor;
			best.prompt = u8"E / A ボタン: 扉を開ける";
		}
	}
	return best;
}

bool Stage::Perform(const Action& action, CollisionWorld& collision, unsigned int& keys)
{
	switch (action.type)
	{
	case ActionType::TakeKey:
	{
		KeyItem& key = m_Keys[action.index];
		key.taken = true;
		key.box->SetVisible(false);
		keys |= 1u << key.id;
		return false;
	}
	case ActionType::OpenDoor:
	{
		// 扉を消して、当たり判定も無効にする(敵も通れるようになる)
		Door& door = m_Doors[action.index];
		door.open = true;
		door.box->SetVisible(false);
		collision.SetBoxEnabled(door.box->GetColliderIndex(), false);
		return true;
	}
	default:
		// Locked は何もしない。Escape(クリア)は Game 側で扱う。
		return false;
	}
}

// =============================================================================
// カメラと表示
// =============================================================================

int Stage::FindShot(const Vector3& position, int current) const
{
	// 今のカメラの範囲(少し広め)にいる間は切り替えない。
	// 部屋の境目で行ったり来たりしても、カメラがチカチカ切り替わらないようにするため。
	if (current >= 0 && current < static_cast<int>(m_Shots.size()) &&
		m_Shots[current].Contains(position, kShotMargin))
	{
		return current;
	}
	for (int i = 0; i < static_cast<int>(m_Shots.size()); ++i)
	{
		if (m_Shots[i].Contains(position, 0.0f))
		{
			return i;
		}
	}
	return current; // どの範囲にも入っていなければ、そのまま
}

const char* Stage::GetObjective(unsigned int keys) const
{
	const bool hasStorageKey = (keys & (1u << KeyStorage)) != 0;
	const bool hasChapelKey = (keys & (1u << KeyChapel)) != 0;
	const bool hasExitKey = (keys & (1u << KeyExit)) != 0;
	// 扉の番号は Build で追加した順(0 = 書斎、1 = 礼拝堂、2 = 出口)
	const bool studyOpen = m_Doors.size() > 0 && m_Doors[0].open;
	const bool chapelOpen = m_Doors.size() > 1 && m_Doors[1].open;

	if (hasExitKey)
	{
		return u8"出口ホールの赤い扉から脱出する";
	}
	if (chapelOpen)
	{
		return u8"礼拝堂の祭壇で出口の鍵を探す";
	}
	if (hasChapelKey)
	{
		return u8"廊下の東の奥にある礼拝堂の扉を開ける";
	}
	if (studyOpen)
	{
		return u8"書斎で鍵を探す";
	}
	if (hasStorageKey)
	{
		return u8"廊下にある書斎の扉を開ける";
	}
	return u8"館のどこかにある鍵を探す";
}

const char* Stage::GetKeyName(int key)
{
	switch (key)
	{
	case KeyStorage: return u8"倉庫の鍵";
	case KeyChapel: return u8"礼拝堂の鍵";
	case KeyExit: return u8"出口の鍵";
	default: return "?";
	}
}
