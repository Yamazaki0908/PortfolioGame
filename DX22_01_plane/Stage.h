#pragma once

#include <SimpleMath.h>
#include <string>
#include <utility>
#include <vector>

#include "Collision.h"

class BoxObject;
class Scene;
class SceneLighting;
class WaypointGraph;

// =============================================================================
// ステージ(9 部屋の館。天井の高さ 4.5m)
//
// 上から見た配置(上が北 = +z、右が東 = +x):
//
//   z=10  +-----------+----[出口]----+--------+----------+
//         | 書斎 (R4) |  出口ホール  [  ] 寝室  |  礼拝堂   |
//         | 礼拝堂の鍵 |    (R5)      |  (R8)  | (R9) 祭壇 |
//         |           |              |        | 出口の鍵  |
//   z=0   +--[扉:鍵1]-+--------[  ]--+-[  ]---+--[扉:鍵2]-+
//         |                   廊下 (R3)                    |
//   z=-4  +--[  ]--+--------[  ]-----+--------+------[  ]--+
//         | 玄関  [  ]   倉庫 (R2)   [  ] 食堂 [  ] 台所   |
//         | (R1)   |   しゃがみ奥に鍵1 |  (R6)  |  (R7)    |
//   z=-12 +--------+------------------+--------+----------+
//        x=-12   x=-2               x=12     x=20       x=26
//   (寝室と礼拝堂の境目は x=19)
//
// 遊びの流れ: 玄関スタート → 倉庫の奥(しゃがまないと入れない)で「倉庫の鍵」
//   → 廊下の書斎の扉を開ける → 書斎で「礼拝堂の鍵」 → 廊下の東の奥の礼拝堂を開ける
//   → 祭壇で「出口の鍵」 → 出口ホールの扉から脱出
// 倉庫 → 食堂 → 台所 → 廊下 と、寝室 ↔ 出口ホール は回り道(敵をまくのに使う)。
//
// このクラスが受け持つもの:
//   - 壁・床・家具の箱を作る(BoxObject = 見た目と当たり判定が同じ箱)
//   - 鍵とドアの状態、プレイヤーが近くで調べたときの処理
//   - 部屋ごとの固定カメラ(CameraShot)と、その部屋の範囲
//   - 敵のウェイポイント、敵ごとのスタート位置と巡回ルート
// =============================================================================

// 部屋ごとの固定カメラ。プレイヤーが範囲(x と z)に入ると、このカメラに切り替わる。
struct CameraShot
{
	const char* roomName = "";   // HUD に出す部屋の名前(UTF-8)
	float minX = 0.0f, maxX = 0.0f, minZ = 0.0f, maxZ = 0.0f; // このカメラが受け持つ範囲
	DirectX::SimpleMath::Vector3 eye{ 0.0f, 0.0f, 0.0f };    // カメラの位置
	DirectX::SimpleMath::Vector3 target{ 0.0f, 0.0f, 0.0f }; // 見る点
	// 0 = 固定の点だけを見る、1 = プレイヤーだけを見る。間の値でプレイヤーを少し追う。
	float trackPlayer = 0.0f;

	bool Contains(const DirectX::SimpleMath::Vector3& position, float margin) const
	{
		return position.x >= minX - margin && position.x <= maxX + margin &&
			position.z >= minZ - margin && position.z <= maxZ + margin;
	}
};

class Stage
{
public:
	// 鍵の種類。持っている鍵はビット(1 << 番号)で表す。
	enum KeyId
	{
		KeyStorage = 0, // 倉庫の鍵: 書斎の扉を開ける
		KeyChapel = 1,  // 礼拝堂の鍵: 礼拝堂の扉を開ける
		KeyExit = 2,    // 出口の鍵: 出口の扉を開ける(= クリア)
		KeyCount
	};

	// 敵 1 体ぶんのスタート位置と巡回ルート
	struct EnemySpawn
	{
		DirectX::SimpleMath::Vector3 position{ 0.0f, 0.0f, 0.0f };
		std::vector<DirectX::SimpleMath::Vector3> patrolRoute;
	};

	struct Door
	{
		const char* name = "";
		BoxObject* box = nullptr;
		int requiredKey = -1;   // 開けるのに必要な鍵(-1 なら鍵なし)
		bool isExit = false;    // 開けたらクリアになる扉
		bool open = false;
		DirectX::SimpleMath::Vector3 center{ 0.0f, 0.0f, 0.0f };
	};

	struct KeyItem
	{
		int id = 0;
		BoxObject* box = nullptr;
		DirectX::SimpleMath::Vector3 position{ 0.0f, 0.0f, 0.0f };
		bool taken = false;
	};

	// プレイヤーが「調べる」ボタンを押したときに起きること
	enum class ActionType
	{
		None,    // 近くに何もない
		TakeKey, // 鍵を拾う
		OpenDoor,// 扉を開ける
		Locked,  // 扉に鍵がかかっていて開かない
		Escape,  // 出口の扉を開けて脱出する
	};

	struct Action
	{
		ActionType type = ActionType::None;
		int index = -1;          // 対象の鍵またはドアの番号
		const char* prompt = ""; // HUD に出す案内(UTF-8)
	};

	// 壁・床・家具・鍵・ドアを作ってシーンに追加し、ウェイポイントを置く
	void Build(Scene& scene, SceneLighting* lighting,
		CollisionWorld& collision, WaypointGraph& waypoints);
	// やり直し: ドアを閉め、鍵を元の場所に戻す
	void Reset(CollisionWorld& collision);

	// playerPosition の近くで調べられるものを探す(一番近いもの)
	Action FindAction(const DirectX::SimpleMath::Vector3& playerPosition, unsigned int keys) const;
	// Action を実行する。ドアが開いて当たり判定が変わったら true
	// (そのときは敵のウェイポイントのつながりを作り直す必要がある)
	bool Perform(const Action& action, CollisionWorld& collision, unsigned int& keys);

	// position を受け持つカメラの番号。今のカメラ current の範囲に少しでもいる間は切り替えない。
	int FindShot(const DirectX::SimpleMath::Vector3& position, int current) const;
	const std::vector<CameraShot>& GetShots() const { return m_Shots; }

	// 今の目標(HUD に出す)
	const char* GetObjective(unsigned int keys) const;
	static const char* GetKeyName(int key);

	DirectX::SimpleMath::Vector3 GetPlayerSpawn() const { return m_PlayerSpawn; }
	const std::vector<EnemySpawn>& GetEnemySpawns() const { return m_EnemySpawns; }
	const std::vector<Door>& GetDoors() const { return m_Doors; }
	const std::vector<KeyItem>& GetKeys() const { return m_Keys; }

private:
	using Gap = std::pair<float, float>; // 壁にあける開口部の範囲(始まり, 終わり)

	// 箱の表面の種類。種類ごとに 1 枚のテクスチャ(assets/texture/stage/ の画像)を貼る。
	// 画像が無ければ、今まで通り色だけで描く。
	enum class Material
	{
		None,  // テクスチャなし(鍵など)
		Floor, // 床
		Wall,  // 壁・柱
		Wood,  // 家具・扉
		Count
	};

	BoxObject* AddBox(const DirectX::SimpleMath::Vector3& min,
		const DirectX::SimpleMath::Vector3& max,
		const DirectX::SimpleMath::Color& color, Material material, bool collide = true);
	// z の位置に、x0〜x1 まで東西に伸びる壁を作る。gaps の所は高さ openingHeight まで開ける。
	void AddWallX(float z, float x0, float x1, const std::vector<Gap>& gaps,
		float openingHeight);
	// x の位置に、z0〜z1 まで南北に伸びる壁を作る
	void AddWallZ(float x, float z0, float z1, const std::vector<Gap>& gaps,
		float openingHeight);
	void AddDoor(const char* name, float x0, float x1, float z, int requiredKey, bool isExit,
		const DirectX::SimpleMath::Color& color);
	void AddKey(int id, const DirectX::SimpleMath::Vector3& position);

	// Build の間だけ使う
	Scene* m_Scene = nullptr;
	SceneLighting* m_Lighting = nullptr;
	CollisionWorld* m_Collision = nullptr;
	// 表面の種類ごとのテクスチャ画像のパス(見つからなければ空)。
	// Build は Renderer の準備より前に呼ばれるので、ここではパスを決めるだけで、読み込みは箱の Init で行う。
	std::wstring m_TexturePaths[static_cast<int>(Material::Count)];

	std::vector<Door> m_Doors;
	std::vector<KeyItem> m_Keys;
	std::vector<CameraShot> m_Shots;
	DirectX::SimpleMath::Vector3 m_PlayerSpawn{ 0.0f, 0.0f, 0.0f };
	std::vector<EnemySpawn> m_EnemySpawns;
};
