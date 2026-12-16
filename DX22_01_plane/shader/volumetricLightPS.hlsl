// =============================================================================
// 懐中電灯の光の筋(ボリュームライト)
//
// 暗い部屋で光が筋に見えるのは、空気中のほこりに当たった光の一部が目の方へ跳ね返るから。
// それをピクセルごとに計算して、画面に足す(加算合成)。
//
//   1. 深度バッファから、このピクセルに写っている壁・床までの距離を求める
//   2. カメラ → 壁 の線を何歩かに分けて進む
//   3. 1 歩ごとに「懐中電灯の円すいの中か」「ライトからどれくらい遠いか」を調べ、光を足していく
//      (円すいの式はモデルを照らす式(modelLighting.hlsli)と同じなので、床の光と筋の形がそろう)
//   4. ライトの方を見ているほど明るくする(ほこりは光を進む向きに多く跳ね返す: 前方散乱)
// 壁より奥へは進まないので、筋は壁で自然に止まる。
// 各点で影の画像も調べるので、机や柱の後ろでは筋が途切れる(空気中に「影の筋」ができる)。
// =============================================================================
#include "modelLighting.hlsli" // b0: ライト(懐中電灯の位置・向き・色・円すいの角度)

cbuffer VolumetricBuffer : register(b1)
{
    matrix InvViewProjection; // 画面の座標 → ワールド座標
    float4 CameraPosition;    // xyz = カメラの位置
    float4 VolumeParams;      // x = 空気の濃さ、y = 強さ、z = 前方散乱の強さ(g)、w = 歩数
    float4 VolumeParams2;     // x = 調べる最大の距離(m)、y = 光が半分に弱まる距離(m)、z = 円すいの絞り、w = 経過時間(秒)
    float4 VolumeParams3;     // x = ほこりのムラ、y = 大きなもやの細かさ(1/m)、z = 細かいほこりの細かさ、w = 流れる速さ(m/秒)
};

Texture2D<float> DepthTexture : register(t0);

struct PS_IN
{
    float4 pos : SV_POSITION; // ピクセルの位置(深度バッファを読む場所)
    float2 uv : TEXCOORD0;    // 画面の左上 = (0, 0)、右下 = (1, 1)
};

// InterleavedGradientNoise(ピクセルごとのばらばらな値)は modelLighting.hlsli にある。
// 歩き始めの位置を少しずつずらすと、歩数が少なくても縞模様が目立たない

// 3D の点 → 0〜1 のばらばらな値
float Hash(float3 p)
{
    p = frac(p * float3(443.897f, 441.423f, 437.195f));
    p += dot(p, p.yzx + 19.19f);
    return frac((p.x + p.y) * p.z);
}

// なめらかにつながった 3D のノイズ(格子の 8 つの角の値を、なめらかに混ぜる)
float ValueNoise(float3 p)
{
    float3 i = floor(p);
    float3 f = frac(p);
    f = f * f * (3.0f - 2.0f * f);
    float n000 = Hash(i);
    float n100 = Hash(i + float3(1.0f, 0.0f, 0.0f));
    float n010 = Hash(i + float3(0.0f, 1.0f, 0.0f));
    float n110 = Hash(i + float3(1.0f, 1.0f, 0.0f));
    float n001 = Hash(i + float3(0.0f, 0.0f, 1.0f));
    float n101 = Hash(i + float3(1.0f, 0.0f, 1.0f));
    float n011 = Hash(i + float3(0.0f, 1.0f, 1.0f));
    float n111 = Hash(i + float3(1.0f, 1.0f, 1.0f));
    return lerp(lerp(lerp(n000, n100, f.x), lerp(n010, n110, f.x), f.y),
                lerp(lerp(n001, n101, f.x), lerp(n011, n111, f.x), f.y), f.z);
}

// 前方散乱(Henyey-Greenstein)。cosAngle = 光の進む向きと、目へ向かう向きの cos。
// g が大きいほど、ライトの方を見たときだけ明るくなる。全体の平均が 1 になるようにしてある
float Phase(float cosAngle, float g)
{
    float g2 = g * g;
    return (1.0f - g2) / pow(max(1.0f + g2 - 2.0f * g * cosAngle, 0.0001f), 1.5f);
}

float4 main(PS_IN input) : SV_TARGET
{
    // ---- 1. このピクセルに写っている点(ワールド座標)を、深度から戻す ----
    float depth = DepthTexture.Load(int3(input.pos.xy, 0));
    float4 ndc = float4(input.uv.x * 2.0f - 1.0f, 1.0f - input.uv.y * 2.0f, depth, 1.0f);
    float4 world = mul(ndc, InvViewProjection);
    world.xyz /= world.w;

    // ---- 2. カメラ → その点 の線を、歩数で分ける ----
    float3 ray = world.xyz - CameraPosition.xyz;
    float rayLength = min(length(ray), VolumeParams2.x); // 何も写っていない所(奥の果て)は最大の距離まで
    float3 direction = normalize(ray);
    float steps = max(VolumeParams.w, 1.0f);
    float stepLength = rayLength / steps;

    float3 flashDirection = normalize(FlashDirection.xyz);
    float maxDistance = max(VolumeParams2.x, 0.001f);
    float falloff = max(VolumeParams2.y, 0.001f);
    float t = stepLength * InterleavedGradientNoise(input.pos.xy); // 歩き始めをずらす

    // ---- 3. 1 歩ごとに、その点がライトにどれだけ照らされているかを足す ----
    float scattered = 0.0f;
    [loop]
    for (int i = 0; i < (int)steps; ++i)
    {
        float3 samplePoint = CameraPosition.xyz + direction * t;
        float3 fromLight = samplePoint - FlashPosition.xyz;
        float distanceToLight = length(fromLight);
        float3 lightToPoint = fromLight / max(distanceToLight, 0.001f);

        // 円すいの中か(モデルを照らすときと同じ式)。絞りで累乗して、ふちを細くする
        // (床を照らす円すいは広いので、そのまま筋にすると霧のようにぼやける。芯の方を強く見せる)
        float cone = FlashCone(lightToPoint, flashDirection);
        cone = pow(cone, VolumeParams2.z);
        // ライトに近いほど明るく(距離の 2 乗で弱まる)、調べる最大の距離に近づくと消える
        float attenuation = 1.0f / (1.0f + (distanceToLight / falloff) * (distanceToLight / falloff));
        float fade = saturate(1.0f - t / maxDistance);
        // ---- 4. 光の進む向き(lightToPoint)と、目へ向かう向き(-direction)が近いほど明るい ----
        float phase = Phase(dot(lightToPoint, -direction), VolumeParams.z);

        // 影: この点とライトの間に物があれば、ここの空気には光が当たっていない(光の筋が途切れる)
        // ほこりの濃さ: 大きなもや + 細かいほこり を、時間でゆっくり流す(光の中だけ計算する)
        float shadow = 1.0f;
        float density = 1.0f;
        if (cone > 0.001f)
        {
            shadow = FlashShadow(samplePoint);
            float3 drift = float3(1.0f, 0.4f, 0.6f) * (VolumeParams2.w * VolumeParams3.w);
            float dust = ValueNoise(samplePoint * VolumeParams3.y + drift) * 0.65f +
                ValueNoise(samplePoint * VolumeParams3.z - drift * 1.7f) * 0.35f;
            density = lerp(1.0f - VolumeParams3.x, 1.0f + VolumeParams3.x, dust);
        }

        scattered += cone * attenuation * fade * phase * shadow * density * stepLength;
        t += stepLength;
    }

    // 空気の濃さをかけて、1 - exp(-x) でなめらかに頭打ちにする。
    // (肩越しのカメラはほぼ光と同じ向きを見ているので、そのまま足すと画面の真ん中が真っ白に飛ぶ)
    // 消えているときはライトの色が 0 なので、何も足されない
    float amount = 1.0f - exp(-scattered * VolumeParams.x);
    // 画面はトーンマップの後なので、露出(目の慣れ)だけ合わせる
    float3 color = FlashColor.rgb * amount * VolumeParams.y * ExposureParams.x;
    return float4(color, 1.0f);
}
