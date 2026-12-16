#pragma once
#include "Camera.h"
#include "CameraDirector.h"
#include "LookInput.h"
#include "ThirdPersonCamera.h"
#include "DebugDraw.h"
#include "GameDebugUI.h"
#include "GameHUD.h"
#include "Gun.h"
#include "SoundEffects.h"
#include "PlayerAnimator.h"
#include "Scene.h"
#include "SceneLighting.h"
#include "FlashlightShadow.h"
#include "VolumetricLight.h"
#include "DustMotes.h"
#include "Collision.h"
#include "Stage.h"
#include "StageLights.h"
#include "WaypointGraph.h"

class BoxObject;
class Enemy;
class Player;
class SkinnedModel;
class StaticModel;
class FlashlightProp;
class HolsterProp;

class Game
{
private:
	// ゲームの流れ(状態)
	enum class State
	{
		Title,    // タイトル画面(Enter / A で開始)
		Playing,  // 遊んでいる
		GameOver, // 敵に捕まった(R / Enter / A でやり直し)
		Clear,    // 出口から脱出した(Enter / A でタイトルへ)
	};

	// カメラ
	Camera  m_Camera;
	// 三人称カメラ(プレイヤーの肩越しに後ろから映す。普段はこれを使う)と、視点を回す入力
	ThirdPersonCamera m_ThirdPerson;
	LookInput m_Look;
	// 部屋ごとの固定カメラ(デバッグ画面で切り替えたときだけ使う)
	CameraDirector m_CameraDirector;
	int m_RoomShot = -1; // プレイヤーがいる部屋の番号(画面に部屋の名前を出すため)
	bool m_CursorFree = false; // Tab でマウスカーソルを出している(デバッグ画面を触るとき)

	// 現在のシーンと、その中にあるゲームオブジェクト
	SceneLighting m_Lighting;
	VolumetricLight m_VolumetricLight; // 懐中電灯の光の筋
	DustMotes m_DustMotes;             // 懐中電灯の光の中に漂うほこりの粒
	FlashlightShadow m_FlashlightShadow; // 懐中電灯の影(シャドウマップ)
	Scene m_Scene;

	// デバッグ描画
	DebugDraw m_DebugDraw;
	GameDebugUI m_DebugUI;
	bool m_ImGuiInitialized = false;
	// デバッグ画面(ImGui のウィンドウと線の表示)を出すか。F1 キーで切り替え。
	// Debug ビルドは最初から表示、Release ビルドは最初は隠す。
#ifdef _DEBUG
	bool m_ShowDebug = true;
#else
	bool m_ShowDebug = false;
#endif

	// ゲーム画面の表示(目標・持ち物・タイトルなど)
	GameHUD m_HUD;
	State m_State = State::Title;
	float m_PlayTime = 0.0f;       // 遊び始めてからの秒数
	unsigned int m_Keys = 0;       // 持っている鍵(ビット。Stage::KeyId の番号)
	Stage::Action m_Action;        // プレイヤーの近くで調べられるもの
	// 懐中電灯の跳ね返り(壁に当たった光が周りを照らす点の光)の今の位置と色。急に飛ばないよう少しずつ動かす
	DirectX::SimpleMath::Vector3 m_BouncePos{ 0.0f, 0.0f, 0.0f };
	DirectX::SimpleMath::Vector3 m_BounceColor{ 0.0f, 0.0f, 0.0f };
	float m_Exposure = 1.0f; // 画面の明るさに掛ける倍率(暗い所では少しずつ目が慣れる)
	int m_PendingWarp = -1;        // デバッグ画面のボタンで頼まれた、ワープ先の部屋(-1 = なし)

	// ステージ(9 部屋の館)、当たり判定、プレイヤー、デバッグ画面に出す「正面のレイ」
	static constexpr float kForwardRayLength = 20.0f; // 正面のレイの長さ
	Stage m_Stage;
	StageLights m_StageLights; // 廊下・倉庫・食堂・礼拝堂のランタンと、出口ホールのシャンデリア
	CollisionWorld m_Collision;
	Player* m_Player = nullptr;
	RaycastHit m_ForwardHit;

	// プレイヤーの 3D モデル(Mixamo の FBX、骨で動くスキンメッシュ)とアニメーション。
	// ファイルは容量と配布条件のためリポジトリに含めず、各自 assets/model/player/ に置く。
	// モデルがないときは仮の体(カプセル)で表示する。
	static constexpr const char* kPlayerModelPath = "assets/model/player/Ch15_nonPBR.fbx";
	static constexpr const char* kPlayerAnimationFolder = "assets/model/player/";
	SkinnedModel* m_PlayerModel = nullptr;
	PlayerAnimator m_PlayerAnimator;
	// クイックターン: 最後に見た旋回の番号と、振り向く前の移動の向き(移動の入力を離すまで使う)
	int m_LastTurnSerial = 0;
	bool m_HoldTurnBasis = false;
	DirectX::SimpleMath::Vector3 m_TurnBasis{ 0.0f, 0.0f, 1.0f };

	// 手に持つ小物: 拳銃(Sketchfab のモデル、CC BY)と懐中電灯(コードで作った自作モデル)。
	// 拳銃のモデルには展示用のマガジンが 4 つ入っているので、銃本体のノードだけを使い、
	// テクスチャは縮小した画像(1024)をマテリアルの名前で指定する。
	static constexpr const char* kGunModelPath =
		"assets/model/gun/minebea-p9-japanese-licence-p220/source/sketchfab_p220.fbx";
	static constexpr const char* kGunTextureFolder =
		"assets/model/gun/minebea-p9-japanese-licence-p220/textures/1k/";
	static constexpr float kGunLength = 20.0f; // 拳銃の全長(cm)。読み込んだ大きさからこの長さに合わせる
	StaticModel* m_GunProp = nullptr;            // 拳銃の本体(マガジンは別に描く)
	StaticModel* m_MagazineProp = nullptr;        // 拳銃のマガジン(リロードで抜いて、左手で差す)
	StaticModel* m_DroppedMagazineProp = nullptr; // リロードで落とした古いマガジン
	FlashlightProp* m_FlashlightProp = nullptr;
	HolsterProp* m_HolsterProp = nullptr; // 右太もものレッグホルスター(銃をしまう所)

	// 拳銃: 弾の数・撃つ間隔・リロード・狙いの絞り。弾がどこに当たるかは Game が調べる(UpdateGun)
	Gun m_Gun;
	bool m_RightTriggerHeld = false; // RT を前のフレームから押しているか(押した瞬間だけ撃つ)
	// 弾の当たり判定の結果
	struct ShotHit
	{
		bool hit = false;    // 何かに当たった
		float distance = 0.0f;
		DirectX::SimpleMath::Vector3 point{ 0.0f, 0.0f, 0.0f }; // 当たった点(当たらなければ届く距離の点)
		int enemy = -1;      // 当たった敵の番号(-1 = 壁・床・家具)
		bool head = false;   // 敵の頭に当たった
	};
	// 最後に撃った弾(デバッグ画面に線で描く)
	DirectX::SimpleMath::Vector3 m_LastShotStart{ 0.0f, 0.0f, 0.0f };
	ShotHit m_LastShot;
	float m_LastShotAge = 999.0f; // 撃ってからの秒数

	// 効果音(プログラムで作った音。assets/sound/ に同じ名前の WAV があればそちらを使う)
	static constexpr const char* kSoundFolder = "assets/sound/";
	SoundEffects m_Sound;
	int m_ReloadSoundStage = 0;      // リロードの音をどこまで鳴らしたか(0 = 抜いた、1 = 差した、2 = スライドを引いた)
	bool m_ReloadFromEmpty = false;  // 弾が 0 からのリロード(最後にスライドを引く)
	int m_LastEquipment = 0;         // 前のフレームで銃を手に持っていたか(1 = 持っていた。変わったらホルスターの音)
	bool m_LastFlashlightOn = false; // 前のフレームの懐中電灯(変わったらスイッチの音)
	float m_StepDistance = 0.0f;     // モデルがないとき: 前の足音から歩いた距離
	DirectX::SimpleMath::Matrix m_GunLocal; // 拳銃の握る位置を原点にして、大きさと向きを直す行列
	// リロードで落とした古いマガジン(重力で落ちながら少し回り、床で止まって、しばらくすると消える)
	DirectX::SimpleMath::Matrix m_DroppedMagazineWorld;
	DirectX::SimpleMath::Vector3 m_DroppedMagazineVelocity{ 0.0f, 0.0f, 0.0f };
	DirectX::SimpleMath::Vector3 m_DroppedMagazineSpinAxis{ 1.0f, 0.0f, 0.0f };
	float m_DroppedMagazineSpin = 0.0f;  // 回る速さ(ラジアン/秒)
	float m_DroppedMagazineFloor = 0.0f; // 床の高さ(落としたときの足の高さ)
	float m_DroppedMagazineTime = 0.0f;  // 落としてからの時間(秒)
	bool m_DroppedMagazineActive = false;
	bool m_DroppedMagazineLanded = false;
	unsigned int m_DropSeed = 7919u;     // 落ち方のばらつき
	DirectX::SimpleMath::Matrix m_ItemWorld; // 手に持つ小物の座標(ワールド)。デバッグ表示にも使う
	bool m_ForwardRayHit = false;

	// 敵が道を探すためのウェイポイント。地点はコンストラクタで置き、リンク(つながり)は
	// すべての当たり判定がそろった Init で作る。ドアが開いたときも作り直す。
	static constexpr float kWaypointLinkDistance = 6.5f;
	WaypointGraph m_Waypoints;
	// 敵(Stage が決めた数だけ作る。スタート位置と巡回ルートは 1 体ずつ違う)
	std::vector<Enemy*> m_Enemies;

	// ---- タイトル画面の演出 ----
	// 玄関の天井から下がった吊りランタンが不規則に明滅し、その下にタイトルの文字が浮かぶ(敵も主人公も出さない)。
	// 決定を押すとランタンのガラスが割れて火が消え、真っ暗になり、その間にカメラを肩越しへ切り替える。
	// 懐中電灯がカチッと点いたら(ここで初めて主人公が見える)、そのまま遊び始める。
	struct TitleScene
	{
		bool bulbOn = true;       // 電球の明滅の大きな流れ(点いている間 / 消えている間)
		float bulbTimer = 0.0f;   // 今の「点いている間 / 消えている間」が終わるまでの秒数
		bool longDark = false;    // 今の消えている間が長い暗転か(長い暗転の後はチカチカしてから点く)
		int stutter = 0;          // 点くときのチカチカの残り回数
		float stutterTimer = 0.0f;
		float dip = 0.0f;         // 点いている間の一瞬のちらつき(残り秒数)
		float bulbLevel = 1.0f;   // このフレームの電球の明るさ(0 = 消えている)
		float time = 0.0f;        // タイトル画面になってからの秒数
		float introTime = -1.0f;  // 決定を押してからの秒数(-1 = まだ押していない)
		unsigned int seed = 2463534242u; // 明滅のばらつき用の乱数
	};
	TitleScene m_Title;
	BoxObject* m_BulbBox = nullptr;  // ランタンのモデルが読み込めなかったときの代わりの光る箱
	BoxObject* m_BulbCord = nullptr; // ランタンを吊るすコード
	// 吊りランタン(Poly Haven の「Brass Diya Lantern」、CC0)
	static constexpr const char* kLanternModelPath =
		"assets/model/lamp/brass_diya_lantern/brass_diya_lantern_2k.fbx";
	static constexpr const char* kLanternTexturePath =
		"assets/model/lamp/brass_diya_lantern/textures/brass_diya_lantern_diff_2k.jpg";
	StaticModel* m_LanternProp = nullptr;
	DirectX::SimpleMath::Matrix m_LanternRest;  // モデル → 止まって下がっているときのワールド座標(大きさと位置)
	DirectX::SimpleMath::Matrix m_BulbWorld;    // 止まっている形 → 今揺れている形(毎フレーム UpdateBulbSwing で作る)
	DirectX::SimpleMath::Vector3 m_FlameRest{ 0.0f, 0.0f, 0.0f }; // 止まっているときの炎の位置(光の出る所)
	void SetupLantern(); // ランタンの大きさ・位置・炎の位置を、読み込んだモデルから決める

	// 電球の揺れ: 天井からばね(少し伸びるコード)で吊るした重りとして動かす。
	// 重力・ばねの力・空気の抵抗で、振り子のように揺れ、上下にも少し弾む。
	// 遊んでいる間も割れた電球は下がったままなので、状態は TitleScene の外に持つ
	DirectX::SimpleMath::Vector3 m_BulbOffset{ 0.0f, 0.0f, 0.0f };   // 止まっている位置からのずれ(m)
	DirectX::SimpleMath::Vector3 m_BulbVelocity{ 0.0f, 0.0f, 0.0f }; // 速さ(m/s)
	void UpdateBulbSwing();     // 電球の揺れを 1 フレーム進め、電球とコードの箱を動かす
	void KickBulb(float speed); // 電球を横へ押す(speed m/s。向きはばらつかせる)
	// 今の電球の光の出る位置と、コードに沿った下向き(光の向き)
	void GetBulbLight(DirectX::SimpleMath::Vector3& position, DirectX::SimpleMath::Vector3& direction) const;

	void EnterTitle();          // タイトル画面にする(ステージを最初の状態にして、演出を最初から)
	void UpdateTitle(bool confirm); // タイトル画面の 1 フレーム(電球の明滅・決定を押した後の演出)
	void UpdateTitleBulb();     // 電球の明滅を進める(長い暗転から点くときは、暗闇で何かが触れたように揺らす)
	void ApplyTitleCamera();    // タイトルのカメラ(決定を押した後は肩越しのカメラへ寄せていく)
	float TitleRandom();        // 0 から 1 の乱数(明滅のばらつき)

	void StartGame();          // 最初から遊び始める(やり直しも同じ)
	void UpdatePlaying();      // 遊んでいる間の 1 フレーム
	void UpdateCamera();       // 三人称カメラ・固定カメラ・デバッグ用カメラのどれかを使う
	bool UsesThirdPerson() const; // 今、三人称カメラを使っているか
	bool IsCameraInsidePlayer() const; // カメラが体のすぐ近くまで寄っているか(体を描かない)
	bool IsPlayerHidden() const; // 主人公を描かないか(タイトル画面の間と、カメラが体のすぐ近くにあるとき)
	void UpdatePlayerModel();  // プレイヤーの 3D モデルのアニメーションと、位置・向き・大きさを合わせる
	void SetupGunProp();       // 拳銃のモデルの大きさと向きを、手に持てるように直す
	// 拳銃のマガジンを置く(リロードでは左手と一緒)。落としたマガジンを落とす・床で止める・消す
	void UpdateMagazines(const DirectX::SimpleMath::Matrix& modelWorld, bool visible, bool holdingGun);
	void UpdateGun();          // 撃つ・リロード(構えている間だけ撃てる)
	void FireShot();           // 1 発撃つ: 弾の当たり判定、敵へのダメージ、銃声、反動
	bool BeginReload();        // リロードを始める(マガジンを抜く音)。始められたら true
	void UpdateFootsteps();    // 足が床に着いたら足音を鳴らす(動き方で大きさが変わる)
	void UpdateItemSounds();   // 持ち替え・懐中電灯のスイッチの音
	// origin から direction へ maxDistance まで弾を飛ばし、壁と敵のうち一番近くで当たったものを返す
	ShotHit TraceShot(const DirectX::SimpleMath::Vector3& origin,
		const DirectX::SimpleMath::Vector3& direction, float maxDistance) const;
	DirectX::SimpleMath::Vector3 GetMuzzlePosition() const; // 銃口の位置(ワールド)
	void UpdateLighting();     // ImGui の値とプレイヤーの懐中電灯からライトを決める
	void RebuildWaypoints();   // ドアの開け閉めに合わせて、敵の通れる道を作り直す
	bool IsAnyEnemyChasing() const; // 追いかけている敵が 1 体でもいるか
	void DrawDebugShapes();    // 当たり判定・敵の視界などの線を描く
	void WarpToRoom(int shot); // デバッグ用: プレイヤーを部屋の真ん中へ移す
	const char* GetStateName() const;

public:
	Game(); // コンストラクタ
	~Game(); // デストラクタ

	bool Init(); // 初期化
	void Update(); // 更新
	void Draw(); // 描画
	void Uninit(); // 終了処理
};
