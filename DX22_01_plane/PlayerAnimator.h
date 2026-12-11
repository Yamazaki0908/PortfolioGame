#pragma once

#include <SimpleMath.h>
#include <string>
#include <vector>

#include "RecoilSpring.h"

class Player;
class SkinnedModel;

// =============================================================================
// プレイヤーのアニメーション
//
// 1. 体全体の動き: 状態(待機・歩き・走り・しゃがみ・しゃがみ歩き)に合わせて、
//    普通の(何も持たない)アニメーションを選ぶ。移動の速さに合わせて再生速度を変える。
//    その場で向きを変えている間(旋回・クイックターン)は、旋回のアニメーションを流す。
//    旋回のアニメーションは腰の回転を取り除いてあり、体の向きはプレイヤーの方で回す。
//    銃を構えている間は、構えたまま歩くアニメーション(前・後ろ・左右)を、進む向きと
//    速さに合わせて混ぜて流す(方向ブレンド)。
//    歩き・走りには、背骨を傾けて姿勢を足す(前傾・動き出しと止まり・曲がるときの傾き)。
// 2. 右腕: 持っているものに合わせて、IK で腕の形を作る(アニメーションの上から差し替える)
//    - ライト: ひじを脇に下ろして曲げ、手は体の前。走るときは手を体に引きつける。
//      アニメーションの腕の振りを少し残して、歩き・走りに合わせて揺らす
//    - 銃: 両手で握り、おなかの前で銃口を斜め下前へ向ける(低い構え)。
//      左手は、お手本の両手持ちの左手を銃に対して同じ所に置く(SupportGunWithLeftHand)
//    - 銃を構えているとき: IK は使わず、構えのアニメーションの両手持ちのまま。
//      上半身をひねって、銃口を画面の真ん中に見えている所へ向ける
//    持ち替えたときは、腕の形をなめらかに次の形へ動かす。
// 3. 握り: 「Pistol Idle」(銃を握っているアニメーション)の最初の姿勢を「お手本」にする。
//    - 指: お手本の指の骨の回転をそのまま写す(握った手の形になる)
//    - 手と小物の関係: お手本の中で「握っている物の座標」が手首から見てどこにあるかを覚えておく
//        銃:   銃口 = お手本の銃の向き(キャラクターの正面)。グリップを握る持ち方
//        ライト: ライトの胴が手の中を斜めに通る持ち方(握りこぶしの穴を、指の向きの方へ倒した向き)。
//               光の向きは、前腕と手首の自然な形(親指を上・手首を小指側へ少し曲げる)から決める(NaturalLightPose)
//    - 手首の向き: 小物を向けたい方向(aim)から小物の向きを決め、お手本の関係を逆にたどって
//      手首の向きを求める(手首のねじれの一部は前腕に回す)
//    こうすると、小物は手に固定され、手は小物の向きに合わせて自然に握る形になる。
// 4. 手に持つ小物の位置: 手首の行列に、覚えておいた関係を掛けて「小物の座標」を作る(GetItemFrame)
//
// 位置や向きは「キャラクターから見た向き」(x = 右、y = 上、z = 前、単位 cm)で決める。
// モデルの向き(Mixamo は -Z が正面)への変換はこのクラスの中で行う。
// =============================================================================
class PlayerAnimator
{
public:
	// 右腕の形と、手に持つ小物の置き方(キャラクターから見た向き、cm)
	struct ArmPose
	{
		DirectX::SimpleMath::Vector3 hand{ 0.0f, 0.0f, 0.0f };   // 肩から見た手首の位置
		DirectX::SimpleMath::Vector3 pole{ 0.0f, -1.0f, 0.0f };  // ひじを向ける方向
		DirectX::SimpleMath::Vector3 aim{ 0.0f, 0.0f, 1.0f };    // 小物の正面(銃口・光)を向ける方向
		// 小物の位置の微調整(小物の右・上・前)。握る形を使うときは握る位置から、使わないときは手首から
		DirectX::SimpleMath::Vector3 itemOffset{ 0.0f, 0.0f, 0.0f };
		// 小物の上を向ける方向。0 のままなら aim から決める(WithUp)。
		// 腕を回すときは aim と一緒に回すので、手首のひねりが腕の向きで変わらない
		DirectX::SimpleMath::Vector3 up{ 0.0f, 0.0f, 0.0f };
	};

	struct Settings
	{
		// ライト(立つ・歩く): ひじを脇に下ろして曲げ、手は腰の前。前腕は前へ下がり、
		// 親指を上にした握りこぶしからライトを前へ出す。
		// (ライトの aim と up は使わない。光の向きは前腕と手首の形から決まる。NaturalLightPose)
		ArmPose flashlight{ { 4.0f, -36.0f, 27.5f }, { 0.5f, -0.5f, -0.72f }, { 0.0f, 0.0f, 1.0f }, { 0.0f, 0.0f, 0.0f } };
		// ライト(走る): ひじをもっと曲げて手を体に引きつける(腕を突き出したまま走らない)
		ArmPose flashlightRun{ { 3.0f, -33.0f, 25.0f }, { 0.5f, -0.5f, -0.7f }, { 0.0f, 0.0f, 1.0f }, { 0.0f, 0.0f, 0.0f } };
		// ライトを手のひらに斜めに握る角度(度)。0 = 握りこぶしの穴をまっすぐ通す。
		// 指の形はお手本(銃のグリップを握る形)のままなので、大きくしすぎると
		// ライトが指の輪から外れる(25 度くらいまで)
		float flashlightGripTiltDeg = 25.0f;
		// ライトを持つ手首の形(度)。前腕に対して手をどう置くか
		float lightWristRollDeg = 0.0f;   // 前腕のひねり: 0 = 親指が真上(手のひらが内側)、+ = 手のひらを下へ向ける
		float lightWristUlnarDeg = 30.0f; // 手首を小指側へ曲げる(親指が上なら、手が下へ曲がる。ライトの先が下がる)
		float lightWristFlexDeg = 0.0f;   // 手首を手のひら側へ曲げる(+)・手の甲側へ反らす(-)
		// アニメーションの右腕の振りを、ライトを持つ手にどれだけ残すか(0 = 止めたまま、1 = 振りそのまま)。
		// 少し残すと、歩き・走りに合わせて光が揺れ、腕が固まって見えない
		float lightSwingWalk = 0.25f;
		float lightSwingRun = 0.5f;
		float runAimYawLimitDeg = 25.0f; // 走っているとき、ライトを左右に向けられる角度(走る先を照らす)
		// 銃(構えていないとき): 両手で握り、おなかの前で銃口を斜め下前へ向ける。
		// いつでも撃てる低い構えのまま、身構えて歩く
		ArmPose gun{ { -9.0f, -30.0f, 26.0f }, { 0.6f, -0.6f, -0.5f }, { -0.15f, -0.7f, 0.7f }, { 0.0f, 0.0f, 0.0f } };
		// 銃(走る): 右手だけで、太ももの横へ腕を下ろして持ち、銃口は地面へ(少し前)。
		// 左手は銃から離し、走りのアニメーションのまま大きく振る(gunRunOneHanded)
		ArmPose gunRun{ { 7.0f, -44.0f, -5.0f }, { 0.3f, -0.1f, -1.0f }, { 0.0f, -0.97f, 0.15f }, { 0.0f, 0.0f, 0.0f } };
		bool gunRunOneHanded = true; // 走るときは左手を銃から離す(片手で下げて持つ)
		// しゃがんでいるときに、銃を持つ手をずらす量(肩から見て、cm)。しゃがみは肩が低いので、
		// そのままだと銃が床の近くまで下がる。上げて体に引き寄せる
		DirectX::SimpleMath::Vector3 gunCrouchOffset{ 0.0f, 26.0f, 8.0f };
		// しゃがんで歩くとき: 両手を体の真ん中、みぞおちの下あたりに寄せて、銃を体の近くに構える
		// (腕を伸ばして前へ突き出さない。身構えて、そっと進む)
		DirectX::SimpleMath::Vector3 gunCrouchWalkOffset{ 4.0f, 10.0f, 12.0f };
		// ライトも同じ(しゃがむと肩が低く、太ももが上がってくるので、手を上げて前へ)
		DirectX::SimpleMath::Vector3 flashlightCrouchOffset{ 0.0f, 16.0f, 8.0f };
		DirectX::SimpleMath::Vector3 flashlightCrouchWalkOffset{ 7.0f, 18.0f, 16.0f };
		// 構えていないときも、左手を銃に添える(お手本の両手持ちの左手を、銃に対して同じ所に置く)
		bool gunTwoHanded = true;
		DirectX::SimpleMath::Vector3 gunLeftPole{ -0.7f, -0.6f, -0.3f }; // 左ひじを向ける方向(外・下・少し後ろ)
		// しゃがんでいるときの左ひじの向き。上半身が前へ倒れているので、下・後ろへ向けると
		// 左の前腕が胸の前を横切ってベストに付く。外へ張り出して、腕を体から離す
		DirectX::SimpleMath::Vector3 gunCrouchLeftPole{ -1.0f, -0.3f, 0.2f };
		// しゃがんで歩くときのひじの向き(銃の左ひじ、銃・ライトの右ひじ)。しゃがみ歩きは上半身が大きく前へ倒れるので、
		// 下へ向けたままだと上腕が脇に沿って、後ろから見ると腕がベストに埋まる。外・上へ張り出して、脇をあける
		DirectX::SimpleMath::Vector3 gunCrouchWalkLeftPole{ -1.0f, 0.0f, 0.1f };
		DirectX::SimpleMath::Vector3 gunCrouchWalkPole{ 1.0f, 0.0f, -0.2f };
		DirectX::SimpleMath::Vector3 flashlightCrouchWalkPole{ 1.0f, 0.4f, 0.3f };
		// しゃがんで歩くときの銃口の向き(キャラクターから見た向き)。斜め 45 度下の前、少し体の内側へ
		DirectX::SimpleMath::Vector3 gunCrouchWalkAim{ -0.1f, -0.7f, 0.7f };
		// お手本の左手は、銃の左横から手のひらを銃へ向けて、右手を包む持ち方。ただし銃から 12cm ほど離れている。
		// 銃身の軸のまわりに少し回して(- = 手を上へ回す。回しすぎると手のひらが銃の上にかぶさる)、
		// 右へ寄せて、右手の指に左手のひらを重ね、親指を銃口の方へ伸ばす持ち方にする
		float gunLeftHandTurnDeg = -15.0f;
		DirectX::SimpleMath::Vector3 gunLeftHandOffset{ 5.0f, 0.0f, 0.0f }; // 左手の位置の微調整(銃の右・上・前、cm)
		// アニメーションの右腕の振りを、銃を持つ手にどれだけ残すか
		// (歩くときは両手で握るので小さく。走るときは片手なので、腕ごと振る)
		float gunSwingWalk = 0.1f;
		float gunSwingRun = 0.6f;
		float gunLeanDeg = 5.0f; // 銃を持っているとき、さらに前かがみにする角度(立つ・歩く・走る)
		float armBlendRate = 10.0f; // 持ち替えたとき、腕が次の形へ動く速さ
		bool grip = true;           // 握る形(指を曲げ、手首を小物の向きに合わせる)を使う
		float forearmTwistShare = 0.6f; // 手首のねじれのうち、前腕に受け持たせる割合(0 = 手首だけでねじる)

		// ---- ライトをカメラの見ている所へ向ける ----
		bool lightFollowsCamera = true;
		float aimYawLimitDeg = 60.0f;   // 体の正面から左右に、どこまで腕を向けるか
		float aimUpLimitDeg = 40.0f;    // 上に、どこまで向けるか
		float aimDownLimitDeg = 55.0f;  // 下に、どこまで向けるか
		// 止まっているとき、カメラがこれ以上横を向いたら体ごと向き直る。
		// 小さくしておくと、ライトと腕が先に動き、体が少し遅れてついてくる(腕だけが動くより自然)
		float bodyTurnStartDeg = 10.0f;
		float bodyTurnRate = 6.0f;      // 体が向き直る速さ(腕の速さ armBlendRate より遅くして、腕が先に動くようにする)
		// 向けた角度のうち、上半身(背骨)のひねりで受け持つ割合。残りを腕で回す。
		// 腕だけで回すと、左を向けたとき腕が胸の前を大きく横切ってしまう
		float aimSpineYawShare = 0.5f;
		float aimSpinePitchShare = 0.45f; // 上下は上半身を反らす・かがめる
		// 上半身で受け持った残りのうち、首と頭で向く割合(頭が照らしている所を見る)
		float aimHeadShare = 0.8f;

		// ---- 銃を構える ----
		float gunAimBlendRate = 12.0f;  // 構える・下ろすときに、腕と上半身が切り替わる速さ
		bool gunAimAtTarget = true;     // 上半身をひねって、銃口を画面の真ん中に見えている所へ向ける
		// 銃口を狙う所へ合わせ続ける速さ。大きいほど、歩きの揺れや体の向き直りの間も銃口が照準からずれない
		float gunAimTrackRate = 30.0f;
		// 上半身で左右に向けてよい角度。立ち止まって構えている間は、足を動かさずに
		// この範囲で狙う(Player の aimHoldDeg より大きくしておく)
		float gunAimYawLimitDeg = 40.0f;
		float gunAimUpLimitDeg = 55.0f;   // 上に向けてよい角度
		float gunAimDownLimitDeg = 55.0f; // 下に向けてよい角度
		// 構えたまま立ち止まって向き直るときの足の踏み替え: 回る向きへの横歩きを混ぜる。
		// 足の速さ = 回る速さ(ラジアン/秒)× aimStepRadius(m)。小さく回るときも aimStepMinSpeed で踏む
		float aimStepRadius = 0.15f;
		float aimStepMinSpeed = 0.6f;

		// ---- 撃ったときの反動 ----
		// 銃は握る所を中心に手首で跳ね上がり、手前へ押し戻される(両手は銃を握ったまま、ひじで受け止める)。
		// 上半身も少し反るが、頭はあまり動かさない。動きはばね(RecoilSpring): すばやく跳ね上がり、少し行き過ぎて戻る
		float recoilGunFlipDeg = 12.0f; // 銃口が跳ね上がる角度
		float recoilKickBack = 4.0f;    // 銃が手前へ押し戻される距離(cm)
		float recoilSideDeg = 2.5f;     // 銃口が左右へぶれる角度の上限(撃つたびにランダム)
		float recoilSpineDeg = 4.0f;    // 上半身が反る角度(銃と両腕も一緒に上がる)
		float recoilHeadSteady = 0.7f;  // 上半身が反った分のうち、首で打ち消す割合(0 = 頭も一緒に動く)
		float recoilFrequency = 3.5f;   // ばねの速さ(1 秒に揺れる回数。大きいほど速く跳ね上がり、速く戻る)
		float recoilDamping = 0.55f;    // ばねの収まりやすさ(0〜1。小さいほど戻るときに行き過ぎる)

		// ---- リロード(手続きで動かす。時刻はリロードの進み 0〜1)----
		// 銃を胸の前へ引き寄せて大きく傾ける → 銃を払って古いマガジンを落とす → 左手が腰のポーチから新しいマガジンを取る →
		// 下から勢いよく押し込む(銃が跳ねる)→ 空からなら左手でスライドを上から引いて離す(銃が前へ押し出される)→
		// 両手持ちに戻る。上半身は少しかがみ、頭は銃をのぞき込む
		bool reloadMotion = true;
		// 胸(Spine2)から見た、リロードするときの握る位置(右・上・前、cm)と、銃の傾き(度)
		DirectX::SimpleMath::Vector3 reloadGunOffset{ 4.0f, -9.0f, 28.0f };
		float reloadGunPitchDeg = 15.0f; // 銃口を上へ
		float reloadGunRollDeg = 35.0f;  // 銃の上を右へ倒す(差し込み口が左手の方を向く)
		float reloadGunYawDeg = -15.0f;  // 銃口を内側(左)へ
		// 腰(Hips)から見た、マガジン入れ(ポーチ)の位置。左手の手のひらの中心がここへ来る(右・上・前、cm)
		DirectX::SimpleMath::Vector3 reloadPouch{ -16.0f, 2.0f, 12.0f };
		float reloadMagTiltDeg = 15.0f;    // マガジンを差す向きの傾き(グリップは下へ行くほど後ろへ傾いている)
		float reloadInsertDistance = 9.0f; // 差し込む前に、差し込み口からどれだけ下で構えるか(cm)
		// 銃の座標(握る所が原点、右・上・前、cm)で、スライドをつかむ左手の手のひらの中心
		DirectX::SimpleMath::Vector3 reloadSlideGrab{ 0.0f, 7.0f, 2.0f };
		float reloadRackDistance = 6.0f;   // スライドを手前へ引く距離(cm)
		float reloadHeadPitchDeg = 18.0f;  // 銃を見るために頭を下げる角度
		float reloadHeadYawDeg = 8.0f;     // 銃の方(右)へ向ける角度
		float reloadSpinePitchDeg = 6.0f;  // 上半身を前へかがめる角度(銃をのぞき込む)
		// 手応え(その瞬間だけ銃が動いて、すぐ戻る)
		float reloadFlickDeg = 14.0f;      // マガジンを落とすとき、銃を払う角度(銃の上を右へ)
		float reloadSlapLift = 1.5f;       // マガジンを手のひらで押し込んだとき、銃が上へ跳ねる量(cm)
		float reloadSlapPitchDeg = 4.0f;   // 同じく銃口が上へ跳ねる角度
		float reloadSlapOvershoot = 0.8f;  // 押し込む手が、差さりきる所の先まで行き過ぎる量(cm)
		float reloadRackKick = 1.5f;       // (空から)スライドを離したとき、銃が前へ押し出される量(cm)
		float reloadRackDipDeg = 4.0f;     // 同じく銃口が下がる角度
		float reloadImpactLength = 0.08f;  // 手応えの長さ(リロードの進み)
		bool reloadMagFingers = true;      // マガジンを持っている間、左手の指でマガジンを握る(右手の銃の握りを左右反転した形)
		// 時刻
		float reloadDropAt = 0.08f;    // 古いマガジンが抜けて落ちる
		float reloadGrabAt = 0.38f;    // ポーチで新しいマガジンをつかむ(このとき手に出る)
		float reloadInsertAt = 0.62f;  // マガジンが差さりきる(差す音)
		float reloadRackAt = 0.82f;    // 空からのとき、スライドを引ききって離す(スライドの音)

		// ---- 持ち替え(手続きで動かす。時刻は Player の swapLightAt・swapGunAt)----
		// ライト → 銃: 右手でライトを右の腰に差す → すぐ下の右太もものホルスターへ手を下ろす →
		// 銃を真上へ抜き、銃口を前へ起こしていつもの構えへ → 最後に左手を添える。銃 → ライトはその逆。
		// 手に持っていない方は、体に付けたまま見せる(銃は右太もものホルスター、ライトは右の腰)
		bool swapMotion = true;
		// 右の太もも(RightUpLeg の付け根)から見た、ホルスターの銃(握る所の位置: 右・上・前、cm)と、
		// 銃口の向き・銃の上の向き(キャラクターから見た向き。立っているときの太ももに対して。脚が動けば一緒に動く)。
		// 銃口は下、スライドは前。腕を下ろした右手がそのまま届く高さ(体の横から抜くので、腕が体にめり込まない)。
		// 太ももの後ろには元のモデルの装備があるので、太ももの外側の前寄りに付ける
		DirectX::SimpleMath::Vector3 holsterOffset{ 13.0f, -8.0f, 6.0f };
		DirectX::SimpleMath::Vector3 holsterAim{ 0.0f, -1.0f, 0.1f };
		DirectX::SimpleMath::Vector3 holsterUp{ 0.0f, 0.1f, 1.0f };
		// 腰(Hips)から見た、ライトを差す所(右の腰の前、ベルトのポーチの外。ホルスターの斜め前上)と、レンズの向き・ライトの上の向き。
		// 腕を下ろした手でライトを握ったときの自然な向き(レンズは前下がり)にそろえ、手首を無理にひねらない
		DirectX::SimpleMath::Vector3 lightClipOffset{ 19.0f, -1.0f, 13.0f };
		DirectX::SimpleMath::Vector3 lightClipAim{ 0.0f, -0.57f, 0.82f };
		DirectX::SimpleMath::Vector3 lightClipUp{ 0.0f, 0.82f, 0.57f };
		// 右ひじを向ける方向: 腰へ手を下ろすときと、太もものホルスターへ手を下ろすとき(どちらも外・後ろ)
		DirectX::SimpleMath::Vector3 swapClipPole{ 0.8f, 0.0f, -0.6f };
		DirectX::SimpleMath::Vector3 swapHolsterPole{ 0.7f, 0.0f, -0.7f };
		// 手が体を通り抜けないように、途中でふくらませる量(キャラクターから見た右・上・前、cm。動きの真ん中で一番出る)
		DirectX::SimpleMath::Vector3 swapReachBulge{ 4.0f, 0.0f, 0.0f }; // 腰 → 太ももへ手を下ろすとき(少し外へ)
		DirectX::SimpleMath::Vector3 swapDrawBulge{ 3.0f, 0.0f, 6.0f };  // 抜いた銃を構えへ運ぶとき
		// 抜くとき: まず銃をホルスターから真上へ(銃口の反対へ)この長さ引き抜き、それから構えへ運ぶ。
		// swapDrawPullShare = 抜き出しに使う割合(つかんでから構え終わるまでのうち)
		float swapDrawPull = 14.0f;
		float swapDrawPullShare = 0.35f;
		// 構えへ運ぶ途中の銃の向き(キャラクターから見た向き)。銃口を下 → 前下がり → いつもの構えへと縦に起こす
		DirectX::SimpleMath::Vector3 swapDrawMidAim{ 0.0f, -0.6f, 1.0f };
		DirectX::SimpleMath::Vector3 swapDrawMidUp{ 0.0f, 1.0f, 0.6f };
		float swapSupportStart = 0.8f; // ここから左手を銃へ添え始める(持ち替えの進み)
		// 銃をつかんでから、ホルスターから手の位置へ移しきるまで(持ち替えの進み)。手が届ききらないときの保険
		float swapDrawSlide = 0.05f;

		// ---- 歩き・走りの姿勢(重さと緊張感)----
		// アニメーションの上から背骨を傾ける。構えているとき・その場で旋回しているときは使わない
		bool posture = true;
		float walkLeanDeg = 6.0f;      // 歩くとき、上半身を前へ傾ける角度(背を丸めて、身構えて歩く)
		float runLeanDeg = 12.0f;      // 走るとき
		float accelLeanPerMps2 = 0.6f; // 動き出しで前へ・止まるとき後ろへ傾く(加速度 1 m/秒² あたりの角度)
		float accelLeanMaxDeg = 6.0f;
		float headLevelShare = 0.7f;   // 前へ傾けた分のうち、首と頭で起こして前を見る割合
		float turnBankPerMps2 = 0.7f;  // 曲がるとき内側へ傾く(横向きの加速度 1 m/秒² あたりの角度)
		float turnBankMaxDeg = 7.0f;
		float postureRate = 6.0f;      // 傾きが目標へ近づく速さ
		// しゃがみ: Mixamo のしゃがみは背中が大きく丸まり、下を向いている。
		// 背中を起こし、顔を上げて、低い姿勢のまま前を見て身構える形にする
		float crouchUprightDeg = 25.0f;     // しゃがんで止まっているとき、背中を起こす角度(背筋を立てて、銃・ライトを胸の前で構える)
		// しゃがんで歩くとき。起こしすぎると背筋が立って浅いしゃがみに見えるので、少しだけにして、
		// 上半身をやや前へ倒したまま(重心を前に)、顔を上げて前を見て、そっと進む
		float crouchWalkUprightDeg = 14.0f;
		float crouchHeadUpDeg = 0.0f;       // さらに顔を上げる角度(止まっているとき。背中を十分起こすので、そのままで前を向く)
		float crouchWalkHeadUpDeg = 20.0f;  // しゃがんで歩くとき(前へ倒した分も起こして、目線は前)
		// しゃがみから立ち上がる: ふわっと浮くのではなく、脚で押し上げる重さを出す
		//   1. 上半身を前へ倒して重心を足の上へ乗せ、押し上げる(standUpLeanTime の間に、前へ倒して戻す)
		//   2. 立ちきったら少し後ろへ揺り戻し、ひざで受け止めて沈んでから落ち着く(standUpSettleTime の間)
		// 頭はその分を首で打ち消して、目線は前のまま
		bool standUpMotion = true;
		float standUpLeanDeg = 14.0f;     // 押し上げるときに前へ倒す角度
		float standUpLeanTime = 0.3f;     // 前へ倒して戻すまでの時間(秒)
		float standUpSettleDeg = 3.0f;    // 立ちきったときに後ろへ揺り戻す角度
		float standUpSettleTime = 0.25f;  // 揺り戻して落ち着くまでの時間(秒)
		float standUpDip = 3.0f;          // 立ちきったときにひざで受け止めて沈む深さ(cm)
		float standUpHeadShare = 0.8f;    // 倒した分のうち、首と頭で打ち消す割合
		float standUpFadeSeconds = 0.25f; // しゃがみのアニメーションから立つアニメーションへ切り替える時間
		// 止まったまましゃがむとき: しゃがむアニメーション(Standing To Crouched)を 1 回流してから、しゃがみの待機へ
		bool crouchDownMotion = true;
		float crouchDownRate = 1.0f;      // しゃがむアニメーションの再生の速さ
		float crouchDownFadeIn = 0.1f;    // 立つ形からしゃがむアニメーションへ切り替える時間(秒)
		float crouchDownFadeOut = 0.3f;   // しゃがむアニメーションから、しゃがみの待機へ切り替える時間(秒)
		// 腰を落とす高さ(cm)。足は床に着けたまま、脚の IK でひざを深く曲げて、低く構える
		float crouchHipDrop = -18.0f;       // しゃがんで止まっているとき(- で腰を上げる。かかとの上に座り込まない)
		float crouchWalkHipDrop = 10.0f;    // しゃがんで歩くとき
		// しゃがんで止まっているときの脚の形。Mixamo のしゃがみはかかとの上に腰を下ろし、ひざを左右へ開くので、
		// 横から見るとカエルのように見える。腰を少し浮かせ、左足を前・右ひざを後ろへ下げて前後に開き、
		// ひざを前へ向けて閉じる(いつでも動ける、身構えたしゃがみ)
		float crouchKneeForward = 0.7f;     // ひざの曲がる向きを、正面へ寄せる割合(0 = アニメーションのまま、1 = 真正面)
		// 足首を動かす量(cm。キャラクターから見た向き、x = 右、y = 上、z = 前)と、つま先を下げる角度(度)。[0] = 左足、[1] = 右足
		// 左足は前へ踏み出し、右足は後ろへ引いてかかとを上げ、つま先を立てる(右ひざが床に近づく)
		DirectX::SimpleMath::Vector3 crouchFootOffset[2] = { { -2.0f, 0.0f, 14.0f }, { 2.0f, 8.0f, -18.0f } };
		float crouchFootPitchDeg[2] = { 0.0f, 50.0f };
		// しゃがみ歩きの足運び。Mixamo のしゃがみ歩きは、1 歩ごとに腰が 11cm も上下し、歩幅が 70cm と大きく、
		// ひざが左右へずれて体が斜めを向く(大股でぴょこぴょこ進む)。腰の高さを保ったまま、小さな歩幅で
		// 足を体の下へ運び、ひざを前へ向けて、静かに滑るように進む形にする
		float crouchWalkBobKeep = 0.3f;     // 腰の上下の揺れを残す割合(0 = 揺れない、1 = アニメーションのまま)
		float crouchWalkBobRate = 2.0f;     // 腰の高さの平均を求める速さ(小さいほど長い時間で平均する)
		float crouchWalkStride = 0.75f;     // 歩幅の割合(1 = アニメーションのまま。小さくすると、その分だけ速く足を運ぶ)
		float crouchWalkKneeForward = 0.5f; // ひざの曲がる向きを、正面へ寄せる割合
		// 足首を動かす量(cm、キャラクターから見た向き)。[0] = 左足、[1] = 右足。右へ寄っている足を体の下へ戻す
		DirectX::SimpleMath::Vector3 crouchWalkFootOffset[2] = { { -3.0f, 0.0f, 0.0f }, { -5.0f, 0.0f, 0.0f } };
		// しゃがみの左腕: アニメーションは左腕を前へ垂らして大きく振るので、体の横へ引き寄せる
		// (肩から見た手首の位置とひじの向き。x はキャラクターの右なので、左腕は外 = -x)
		ArmPose crouchLeftArm{ { -2.0f, -24.0f, 20.0f }, { -1.0f, -0.2f, -0.6f }, { 0.0f, 0.0f, 1.0f }, { 0.0f, 0.0f, 0.0f } };
		// しゃがんで歩くときの左の手首の位置(肩から)。腰を落として太ももが上がるので、手も上げる
		DirectX::SimpleMath::Vector3 crouchWalkLeftHand{ -4.0f, -20.0f, 22.0f };
		float crouchLeftArmWeight = 0.75f;  // どれだけ引き寄せるか(0 = アニメーションのまま)

		// ---- 足音(足首が床に着いた瞬間)----
		float footLiftHeight = 6.0f;     // 一番低い高さからこれだけ上がったら「足を上げた」(cm)
		float footContactHeight = 2.5f;  // 上げた足がここまで下りたら「着いた」= 1 歩(cm)
		float footLowestRelax = 3.0f;    // 覚えた一番低い高さを、1 秒にこれだけ上へ戻す(cm)
	};

	// folder の中のアニメーションのファイルを読み込む。モデルの読み込み(Init)の後に呼ぶ。
	void Load(SkinnedModel& model, const std::string& folder);
	// 旋回のアニメーション(その場で左・右へ、クイックターン)の「時間 → 回った角度」を
	// プレイヤーに渡す。Load の後に 1 回。プレイヤーはこの角度どおりに体の向きを回す
	void ProvideTurnCurves(const SkinnedModel& model, Player& player) const;
	// 最初の状態(待機)に戻す
	void Reset(SkinnedModel& model, const Player& player);
	// 毎フレーム、UpdateAnimation の前: プレイヤーの状態から体全体のアニメーションを選ぶ
	void Update(SkinnedModel& model, const Player& player, bool caught);
	// 毎フレーム、UpdateAnimation の後: 右腕を IK で動かし、手に持つ小物の座標を求める
	void ApplyArm(SkinnedModel& model, const Player& player, bool caught, float deltaTime);

	// ライトで照らしたい点(ワールド座標)。毎フレーム、ApplyArm の前に Game が渡す。
	// 渡さないフレームは ClearAimTarget で消す(いつもの「正面の少し下」を照らす)
	void SetAimTarget(const DirectX::SimpleMath::Vector3& worldPoint) { m_AimTargetWorld = worldPoint; m_HasAimTarget = true; }
	void ClearAimTarget() { m_HasAimTarget = false; }
	// 撃った: 上半身を跳ね上げる(だんだん元の構えに戻る)
	void Kick();
	// リロードの様子。毎フレーム、ApplyArm の前に Game が渡す(progress = 0〜1、fromEmpty = 弾が 0 からのリロード)
	void SetReload(bool active, float progress, bool fromEmpty);
	// マガジンの座標(GetItemFrame と同じ「小物の座標」。銃のモデルのマガジンの部品をこの座標で描く)。
	// 差してある間は銃と一緒、リロードで手に持っている間は左手と一緒。抜いてから取り出すまでは false(見せない)
	bool GetMagazineFrame(DirectX::SimpleMath::Matrix& frame) const;
	// リロードで古いマガジンが抜けた瞬間に 1 回だけ true を返し、そのときのマガジンの座標を渡す(Game が落とす)
	bool ConsumeMagazineDrop(DirectX::SimpleMath::Matrix& frame);
	// 毎フレーム、ApplyArm の後: 足首の高さから、足が床に着いた瞬間(足音)を見つける
	void DetectFootsteps(const SkinnedModel& model, bool caught, float deltaTime);
	// 前に呼んでから足が床に着いた回数(呼ぶと 0 に戻る)
	int TakeFootsteps();

	// お手本(Pistol Idle)を読み込めて、握る形を使えるか
	bool HasGrip() const { return m_HasGrip; }
	// 手に持つ小物の座標(モデル空間)。原点 = 握る位置、+Z = 小物の正面、+Y = 小物の上
	const DirectX::SimpleMath::Matrix& GetItemFrame() const { return m_ItemFrame; }
	// 銃とライトの座標(小物の座標と同じ形)。手に持っている方は手と一緒、持っていない方は体に付けた所
	// (銃は左脇のホルスター、ライトは右の腰)
	const DirectX::SimpleMath::Matrix& GetGunFrame() const { return m_GunFrame; }
	const DirectX::SimpleMath::Matrix& GetLightFrame() const { return m_LightFrame; }
	// 右太もものホルスターに入れた銃の座標(モデル空間)。ホルスターの小物はこの座標で描く
	const DirectX::SimpleMath::Matrix& GetHolsterFrame() const { return m_HolsterFrame; }
	// 構えの度合い(0 = 下ろしている、1 = 構えている。切り替えのときは途中の値)
	float GetAimWeight() const { return m_AimWeight; }
	// モデルの正面とプレイヤーの向きのずれ(ラジアン)。プレイヤーの向きにこれを足して回す。
	float GetModelYawOffset() const { return m_YawOffset; }
	Settings& GetSettings() { return m_Settings; }

	// 読み込んだモデルを何倍して表示しているか(Mixamo はセンチメートルなので 0.01)。
	static constexpr float kModelScale = 0.01f;

private:
	float RateFor(const SkinnedModel& model, int clip, float speed) const;
	// 手首から見た小物の座標(回転と位置)。持ち替えのときに 2 つの握り方を混ぜられるように分けて持つ
	struct GripFrame
	{
		DirectX::SimpleMath::Quaternion rotation;
		DirectX::SimpleMath::Vector3 position{ 0.0f, 0.0f, 0.0f };
	};

	// お手本のアニメーションから、指の形と「手と小物の関係」を作る
	void LoadGrip(SkinnedModel& model, const std::string& path);
	// お手本の中で、握っている物の正面が forward、上が up を向いていたとしたときの「手首から見た物」
	GripFrame MakeGrip(DirectX::SimpleMath::Vector3 forward, DirectX::SimpleMath::Vector3 up) const;
	// ライトの軸の向き(forward)と上(up)。お手本のモデル空間で、握りこぶしの穴を指の向きの方へ倒した向き
	void FlashlightAxes(DirectX::SimpleMath::Vector3& forward, DirectX::SimpleMath::Vector3& up) const;
	// ライトの握り方(手首から見たライトの座標)
	GripFrame MakeFlashlightGrip() const;
	// ライトを持つ腕のいつもの形(立つ・歩くときの形と、走るときの形を m_RunWeight で混ぜたもの)。
	// 光の向きは NaturalLightPose で、前腕と手首の形から決める
	ArmPose FlashlightBase() const;
	// 手首の位置とひじの向き(pose.hand, pose.pole)から前腕の向きを求め、手首を自然な形
	// (lightWrist〜)に置いたときの、ライトの向き(pose.aim)と上(pose.up)を入れる。
	// 照らす向きへは、この形を腕ごと回して向ける(AimedFlashlightPose)ので、手首の形はいつも同じに保たれる
	ArmPose NaturalLightPose(ArmPose pose) const;
	// ライトを持つ腕の形。base を、照らしたい向き(yaw, pitch)へ腕ごと回した形にする
	ArmPose AimedFlashlightPose(const ArmPose& base, float yaw, float pitch) const;
	// 照らしたい点の向き(キャラクターから見た左右 yaw・上下 pitch、ラジアン、範囲に収めたもの)
	bool AimAngles(const SkinnedModel& model, float yawLimit, float& yaw, float& pitch) const;
	// nodes の骨(腰に近い方から)を等分してひねる。yaw = 左右、pitch = 上下、roll = 横へ傾ける(+ = 右へ)
	// (ラジアン、全体で)
	void TwistChain(SkinnedModel& model, const std::vector<int>& nodes, float yaw, float pitch, float roll = 0.0f) const;
	// 歩き・走りの姿勢: 前へ傾ける・動き出しと止まりで傾ける・曲がるとき内側へ傾ける
	void ApplyPosture(SkinnedModel& model, const Player& player, bool caught, float deltaTime);
	// しゃがみから立ち上がる動きを進め、今の「前へ倒す角度(ラジアン、+ = 前)」と「腰を沈める深さ(cm)」を返す
	void UpdateStandUp(const Player& player, float deltaTime, float& lean, float& dip);
	// 腰を drop(cm)だけ落とし、足首は元の位置・向きのまま、脚の IK でひざを深く曲げる
	void LowerHips(SkinnedModel& model, float drop);
	// 脚の形を変える: 腰を drop(cm)だけ落とし(- で上げる)、足首を footOffset(キャラクターから見た向き、cm)だけ動かして
	// つま先を footPitch(ラジアン、+ = 下げる)だけ下げ、ひざの曲がる向きを kneeForward の割合だけ正面へ寄せる。
	// [0] = 左足、[1] = 右足
	// strideScale: 足首の前後の位置(腰から見た)を、この割合に縮める(歩幅を小さくする)
	void ShapeLegs(SkinnedModel& model, float drop, const DirectX::SimpleMath::Vector3 footOffset[2],
		const float footPitch[2], float kneeForward, float strideScale = 1.0f);
	// しゃがみの左腕を、体の横へ引き寄せる(m_CrouchWeight の割合で)
	void TuckLeftArm(SkinnedModel& model, bool caught);
	// アニメーションの右腕の振り(手首の、いつもの位置からのずれ。キャラクターから見た向き、cm)
	DirectX::SimpleMath::Vector3 MeasureArmSwing(const SkinnedModel& model, float deltaTime);
	// 銃を持つ腕のいつもの形(立つ・歩くときの形と、走るときの形を m_RunWeight で混ぜたもの)
	ArmPose GunBase() const;
	// 銃を持っているとき(構えていないとき)、左手を銃に添える。右腕と小物の座標(m_ItemFrame)が決まった後に呼ぶ
	void SupportGunWithLeftHand(SkinnedModel& model, bool caught);
	// 撃ったときの反動で、銃を握る所を中心に跳ね上げて手前へ押し戻す(amount = 0〜1 くらい)。
	// 両腕を IK で動かして両手は銃を握ったまま。小物の座標(m_ItemFrame)が決まった後に呼ぶ
	void ApplyGunRecoil(SkinnedModel& model, float amount);
	// リロードの動き(銃を胸の前へ、左手でマガジンを替える・スライドを引く、頭は銃を見る)。
	// ApplyArm の最後、左手を銃に添えた後に呼ぶ(左手を上書きする)。マガジンの座標もここで決める
	void ApplyReload(SkinnedModel& model, bool caught);
	// 体に付けた小物の座標(モデル空間): 骨 node の、お手本の立ち姿(Idle の最初)での位置から offset だけ離した所に、
	// aim・up(キャラクターから見た向き)の向きで置き、今の骨と一緒に動かす
	DirectX::SimpleMath::Matrix SocketFrame(const SkinnedModel& model, int node, const DirectX::SimpleMath::Matrix& reference,
		const DirectX::SimpleMath::Vector3& offset, const DirectX::SimpleMath::Vector3& aim, const DirectX::SimpleMath::Vector3& up) const;
	// 持ち替えの動き: 右腕を IK で、ライト ⇄ 腰 ⇄ 脇のホルスター ⇄ 銃の構え の順に動かし、
	// 小物の座標(m_ItemFrame・m_GunFrame・m_LightFrame)を決める。持ち替えていないときは false(何もしない)
	bool ApplySwap(SkinnedModel& model, const Player& player, const DirectX::SimpleMath::Vector3& armSwing);
	// 左手の手のひらの中心を palmPoint に置き、指を finger、手のひらを palm の向きへ向けた手首の行列(モデル空間)
	DirectX::SimpleMath::Matrix LeftHandFrame(DirectX::SimpleMath::Vector3 finger, DirectX::SimpleMath::Vector3 palm,
		const DirectX::SimpleMath::Vector3& palmPoint) const;
	// up が決まっていない形に、aim から決めた up を入れる
	ArmPose WithUp(ArmPose pose) const;
	// aim と up(キャラクターから見た向き)から、小物の向き(回転だけの行列)を作る
	DirectX::SimpleMath::Matrix ItemRotation(const DirectX::SimpleMath::Vector3& aim, const DirectX::SimpleMath::Vector3& up) const;
	// キャラクターから見た向き → モデル空間の向き
	DirectX::SimpleMath::Vector3 ToModel(const DirectX::SimpleMath::Vector3& character) const;
	// モデル空間の向き → キャラクターから見た向き
	DirectX::SimpleMath::Vector3 ToCharacter(const DirectX::SimpleMath::Vector3& model) const;

	Settings m_Settings;
	int m_Idle = -1;
	int m_Walk = -1;
	int m_Run = -1;
	int m_CrouchIdle = -1;
	int m_CrouchWalk = -1;
	int m_StandToCrouch = -1;      // 立った所からしゃがむ(1 回だけ流す)
	bool m_CrouchingDown = false;  // しゃがむアニメーションを流している間
	bool m_WasCrouchState = false; // 前のフレームでしゃがみ(止まっている・歩いている)だったか
	int m_Dying = -1;
	int m_TurnLeft = -1;   // その場で左へ向きを変える
	int m_TurnRight = -1;  // その場で右へ向きを変える
	int m_QuickTurn = -1;  // クイックターン(180 度振り向く)
	int m_TurnSerial = 0;  // 最後に再生を始めた旋回の番号(Player::TurnState::serial)

	// 構えたまま歩くアニメーション(前・後ろ・左右)。進む向きは読み込んだアニメーションの
	// 移動の向きから求める(キャラクターから見た向き、x = 右、y = 前)
	struct AimWalk
	{
		int clip = -1;
		DirectX::SimpleMath::Vector2 direction{ 0.0f, 1.0f };
	};
	int m_AimIdle = -1;            // 構えて立っている(Pistol Idle)
	std::vector<AimWalk> m_AimWalks;
	float m_AimWeight = 0.0f;      // 構えの度合い(腕の IK と、構えのアニメーションの腕を混ぜる)
	float m_GunAimYaw = 0.0f;      // 銃口を狙う所へ向けるための、上半身のひねり(ラジアン)
	float m_GunAimPitch = 0.0f;
	RecoilSpring m_Recoil;         // 撃ったときの反動(一番跳ね上がったときに 1。ばねで 0 に戻る)
	float m_RecoilSide = 0.0f;     // 今の反動の左右のぶれ(-1〜1。撃つたびに決める)
	unsigned int m_RecoilSeed = 2463534242u;
	// 構えたまま歩くアニメーションを、進む向きと速さに合わせて混ぜて再生する
	void PlayAimBlend(SkinnedModel& model, const Player& player) const;
	// 銃口を狙う所へ向けるには、上半身を左右・上下にどれだけ回せばよいか(アニメーションのままの姿勢で測る)
	bool GunAimCorrection(const SkinnedModel& model, float& yaw, float& pitch) const;
	float m_YawOffset = 0.0f;

	// モデル空間での、キャラクターの前と右(前へ歩くアニメーションの進む向きから求める)
	DirectX::SimpleMath::Vector3 m_ModelForward{ 0.0f, 0.0f, 1.0f };
	DirectX::SimpleMath::Vector3 m_ModelRight{ 1.0f, 0.0f, 0.0f };

	// 右腕の骨
	int m_Shoulder = -1;
	int m_Elbow = -1;
	int m_Hand = -1;
	// 左腕の骨(しゃがみのとき、体の横へ引き寄せる)
	int m_LeftShoulder = -1;
	int m_LeftElbow = -1;
	int m_LeftHand = -1;
	float m_UpperArmLength = 24.0f; // 右の上腕と前腕の長さ(cm。モデルから測る)
	float m_LowerArmLength = 24.0f;
	std::vector<int> m_SpineNodes; // 背骨(腰に近い方から)。ライトを向けるとき上半身をひねる
	std::vector<int> m_HeadNodes;  // 首と頭。照らしている所を見る

	// 足音(0 = 左足、1 = 右足)
	int m_FootNodes[2] = { -1, -1 };
	float m_FootLowest[2] = { 1000.0f, 1000.0f }; // アニメーションで一番低かった足首の高さ(cm)
	bool m_FootLifted[2] = { false, false };      // 足を上げている(次に下りたら 1 歩)
	int m_PendingSteps = 0;                       // まだ取り出していない足音の数

	// 握り(お手本から作る)
	bool m_HasGrip = false;
	std::vector<int> m_FingerNodes;   // 右手の指の骨(親指も含む)
	std::vector<DirectX::SimpleMath::Quaternion> m_FingerRotations; // お手本での指のローカルな回転
	DirectX::SimpleMath::Matrix m_ReferenceHand;          // お手本の手首の行列(モデル空間)
	DirectX::SimpleMath::Vector3 m_ReferenceGrip;         // お手本で握っている物の中心
	DirectX::SimpleMath::Vector3 m_ReferenceFistAxis;     // お手本の握りこぶしの穴の向き(小指側 → 親指側)
	DirectX::SimpleMath::Vector3 m_ReferenceHandPoint{ 0.0f, 0.0f, 1.0f }; // お手本の手の指す向き(手首 → 中指の付け根)
	DirectX::SimpleMath::Vector3 m_HandPointLocal{ 0.0f, 1.0f, 0.0f };     // 手の指す向き(手首から見た向き)
	GripFrame m_GunGrip;                                  // 銃の握り方(読み込みのときに決まる)
	// 両手持ちの左手(お手本から作る)
	bool m_HasLeftGrip = false;
	std::vector<int> m_LeftFingerNodes;                         // 左手の指の骨
	std::vector<DirectX::SimpleMath::Quaternion> m_LeftFingerRotations; // お手本での左手の指のローカルな回転
	std::vector<DirectX::SimpleMath::Quaternion> m_LeftMagFingerRotations; // マガジンを握る左手の指(右手の銃の握りを左右反転)
	DirectX::SimpleMath::Matrix m_LeftHandInGun;                // 銃から見た左手: 左手 = これ × 銃
	// 左手首の座標で見た、指の向き・手のひらの向き・手のひらの中心(お手本の指の付け根から求める)
	DirectX::SimpleMath::Vector3 m_LeftFingerLocal{ 0.0f, 1.0f, 0.0f };
	DirectX::SimpleMath::Vector3 m_LeftPalmLocal{ 0.0f, 0.0f, 1.0f };
	DirectX::SimpleMath::Vector3 m_LeftPalmCenterLocal{ 0.0f, 5.0f, 0.0f };

	// リロード
	bool m_ReloadActive = false;
	float m_ReloadProgress = 0.0f;
	bool m_ReloadFromEmpty = false;
	bool m_ReloadDropped = false;      // このリロードで、もう古いマガジンを落としたか
	bool m_MagazineDropPending = false; // 落とした座標を、まだ Game が受け取っていない
	DirectX::SimpleMath::Matrix m_MagazineDropFrame;
	DirectX::SimpleMath::Matrix m_MagazineFrame; // 今のマガジンの座標(小物の座標)
	bool m_MagazineVisible = true;
	int m_ChestNode = -1; // Spine2(リロードで銃を引き寄せる胸)
	int m_HipsNode = -1;  // Hips(マガジン入れの位置の基準)
	float m_GunWeight = 0.0f; // 0 = ライトの握り方、1 = 銃の握り方(持ち替えのとき少しずつ変える)
	DirectX::SimpleMath::Matrix m_ItemInHand;         // 今の握り方: 小物 = これ × 手首
	DirectX::SimpleMath::Matrix m_HandInItemRotation; // 今の握り方の逆向き(小物から見た手首の向き、回転だけ)

	DirectX::SimpleMath::Vector3 m_AimTargetWorld{ 0.0f, 0.0f, 0.0f }; // ライトで照らしたい点(ワールド)
	bool m_HasAimTarget = false;

	float m_LookYaw = 0.0f;   // 今、体の正面からライトを向けている角度(いつもの向きとの差。ラジアン。少しずつ近づける)
	float m_LookPitch = 0.0f; // 上半身と頭のひねりは、ここから割合で決める

	// 歩き・走りの姿勢
	float m_RunWeight = 0.0f;    // 走っている度合い(0 = 立つ・歩く、1 = 走る。少しずつ変える)
	float m_Lean = 0.0f;         // 今、上半身を前へ傾けている角度(ラジアン)
	float m_Bank = 0.0f;         // 今、横へ傾けている角度(ラジアン、+ = 右)
	float m_HeadLift = 0.0f;     // 今、首と頭を起こしている角度(ラジアン)
	float m_CrouchWeight = 0.0f; // しゃがんでいる度合い(左腕を引き寄せる。少しずつ変える)
	float m_CrouchMove = 0.0f;   // しゃがんで歩いている度合い(0 = 止まっている、1 = しゃがみ歩きの速さ)
	float m_StandUpTime = -1.0f; // しゃがみから立ち上がり始めてからの時間(秒。-1 = 立ち上がっていない)
	bool m_WantedCrouch = false; // 前のフレームでしゃがみたかったか(立ち上がり始めを見つける)
	float m_HipMean = 0.0f;      // しゃがみ歩きの腰の高さの平均(キャラクターから見た上向き、cm)。上下の揺れを抑える基準
	// 脚の骨(しゃがみで腰を落とすとき、足を床に着けたままひざを曲げる)。[0] = 左、[1] = 右
	struct LegNodes
	{
		int upper = -1; // 太もも
		int lower = -1; // すね
		int foot = -1;  // 足首
	};
	LegNodes m_Legs[2];
	float m_LastSpeed = 0.0f;    // 前のフレームの速さ(加速度を求める)
	float m_LastYaw = 0.0f;      // 前のフレームの向き(曲がる速さを求める)
	float m_Accel = 0.0f;        // 前後の加速度(m/秒²、ならしたもの)
	bool m_HasLastMotion = false;
	// 右腕の振り: アニメーションの手首の位置(肩から)の、ならした位置。振り = 今の位置 - これ
	DirectX::SimpleMath::Vector3 m_SwingCenter{ 0.0f, 0.0f, 0.0f };
	bool m_HasSwingCenter = false;

	ArmPose m_CurrentArm;  // 今の腕の形(持ち替えのとき、次の形へ少しずつ近づける)
	ArmPose m_LightArm;    // ライトを持つ腕の形(持ち替えの始まり・終わりの形。銃を持っている間も、照らす向きへ近づけておく)
	bool m_ArmInitialized = false;
	DirectX::SimpleMath::Matrix m_ItemFrame;
	// 持ち替え
	float m_SupportWeight = 1.0f;                // 左手を銃に添える度合い(持ち替えの終わりに添える)
	DirectX::SimpleMath::Matrix m_GunFrame;      // 銃の座標(手か、ホルスター)
	DirectX::SimpleMath::Matrix m_LightFrame;    // ライトの座標(手か、腰)
	DirectX::SimpleMath::Matrix m_HolsterFrame;  // 右太もものホルスターに入れた銃の座標(毎フレーム、太ももの骨から求める)
	DirectX::SimpleMath::Matrix m_ClipFrame;     // 右の腰に付けたライトの座標(毎フレーム、腰の骨から求める)
	DirectX::SimpleMath::Matrix m_ChestReference; // お手本の立ち姿(Idle の最初)での胸(Spine2)の行列
	DirectX::SimpleMath::Matrix m_HipsReference;  // 同じく腰(Hips)の行列
	DirectX::SimpleMath::Matrix m_ThighReference; // 同じく右の太もも(RightUpLeg)の行列
};
