// 点の光の数。SceneLighting::kMaxPointLights と同じにすること。
// 0 番は一瞬だけ光るもの(銃口の光・タイトルのランタン)、1 番から後ろはステージに置いた明かり
#define POINT_LIGHT_COUNT 12

cbuffer LightBuffer : register(b0)
{
    float4 LightDirection;
    float4 LightColor;
    float4 AmbientColor;
    float4 FlashPosition;
    float4 FlashDirection;
    float4 FlashColor;
    float4 FlashParams;
    // ---- 懐中電灯の影 ----
    matrix FlashViewProjection; // ワールド座標 → ライトから見た画面の座標
    float4 ShadowParams;        // x = 影を使うか、y = 面の外側へずらす距離(m)、z = 影の画像の 1 ピクセルの大きさ
    // ---- 点の光(銃口の光と、ステージに置いた明かり)----
    float4 PointPosition[POINT_LIGHT_COUNT];  // xyz = 位置、w = 届く距離
    float4 PointColor[POINT_LIGHT_COUNT];     // 0 のときは光っていない
    // 光が届く部屋の箱。影を付けない光なので、そのままだと壁を突き抜けて隣の部屋まで照らしてしまう。
    // 箱の外へ出ると PointBoundsMax.w(m)の幅で消える。PointBoundsMin.w が 0 なら箱を使わない
    float4 PointBoundsMin[POINT_LIGHT_COUNT];
    float4 PointBoundsMax[POINT_LIGHT_COUNT];
};

// i 番の点の光が worldPos にどれだけ届くか(色を掛ける前の 0 から 1)。面の向きは入れない
float PointLightReach(int i, float3 worldPos)
{
    float pointDistance = length(PointPosition[i].xyz - worldPos);
    float falloff = saturate(1.0f - pointDistance / max(PointPosition[i].w, 0.001f));
    float reach = falloff * falloff;
    if (PointBoundsMin[i].w > 0.5f)
    {
        // 箱からどれだけはみ出しているか(中なら 0)
        float3 outside = max(max(PointBoundsMin[i].xyz - worldPos, worldPos - PointBoundsMax[i].xyz), 0.0f);
        reach *= saturate(1.0f - length(outside) / max(PointBoundsMax[i].w, 0.001f));
    }
    return reach;
}

// 影の画像(ライトから見た深度)と、深度を比べるサンプラー
Texture2D<float> ShadowMap : register(t1);
SamplerComparisonState ShadowSampler : register(s1);

// 懐中電灯の光が worldPos に届いているか(1 = 届く、0 = 影)。
// ライトから見た画面の座標に直し、影の画像に書かれた「ライトに一番近い物の深度」と比べる。
// この点の方が奥なら、間に何かがあって光がさえぎられている。
// サンプラーが周りの 2x2 ピクセルで比べて混ぜるので、ふちは少しなめらかになる
// worldPos を影の画像の座標(uv と深度)に直す。画像の中に写っていれば true。
// (ライトの後ろや、影を調べる距離より遠い所、画像の外は false = 影なし)
bool ToShadowMap(float3 worldPos, out float2 uv, out float depth)
{
    float4 clip = mul(float4(worldPos, 1.0f), FlashViewProjection);
    float w = max(clip.w, 0.0001f);
    float3 ndc = clip.xyz / w;
    uv = ndc.xy * float2(0.5f, -0.5f) + 0.5f;
    depth = ndc.z;
    return ShadowParams.x > 0.5f && clip.w > 0.0001f &&
        all(uv >= 0.0f) && all(uv <= 1.0f) && ndc.z <= 1.0f;
}

float FlashShadow(float3 worldPos)
{
    float lit = 1.0f;
    float2 uv;
    float depth;
    if (ToShadowMap(worldPos, uv, depth))
    {
        lit = ShadowMap.SampleCmpLevelZero(ShadowSampler, uv, depth);
    }
    return lit;
}

// 面を照らすとき用: 3x3 の 9 か所で比べて平均し、影のふちをやわらかくする(PCF)。
// 調べる点を面の外側へ少しずらし、光の当たる面に自分の影(しま模様)が出ないようにする
float FlashShadowSoft(float3 worldPos, float3 normal)
{
    float lit = 1.0f;
    float2 uv;
    float depth;
    if (ToShadowMap(worldPos + normal * ShadowParams.y, uv, depth))
    {
        lit = 0.0f;
        [unroll]
        for (int y = -1; y <= 1; ++y)
        {
            [unroll]
            for (int x = -1; x <= 1; ++x)
            {
                lit += ShadowMap.SampleCmpLevelZero(ShadowSampler, uv + float2(x, y) * ShadowParams.z, depth);
            }
        }
        lit /= 9.0f;
    }
    return lit;
}

float3 GetModelBrightness(float3 worldNormal, float3 worldPos)
{
    float3 normal = normalize(worldNormal);
    float3 toLight = normalize(-LightDirection.xyz);
    float diffuse = saturate(dot(normal, toLight));
    float3 brightness = AmbientColor.rgb + LightColor.rgb * diffuse;

    float3 fromLight = worldPos - FlashPosition.xyz;
    float distanceToLight = length(fromLight);
    float3 lightToSurface = fromLight / max(distanceToLight, 0.001f);
    float3 flashDir = normalize(FlashDirection.xyz);

    float cone = smoothstep(
        FlashParams.y, FlashParams.z,
        dot(lightToSurface, flashDir));
    float rangeFactor = saturate(
        1.0f - distanceToLight / max(FlashParams.x, 0.001f));
    float facing = saturate(dot(normal, -lightToSurface));

    // 光の円すいの中で、さえぎる物がなければ照らす
    // (HLSL の ? : は両方を計算してしまうので、if で円すいの外は影を調べないようにする)
    float shadow = 1.0f;
    if (cone > 0.0f && facing > 0.0f)
    {
        shadow = FlashShadowSoft(worldPos, normal);
    }
    brightness += FlashColor.rgb * cone * rangeFactor * facing * shadow;

    // 点の光(銃口の光・ステージの明かり): 全方向へ。距離の 2 乗でなめらかに弱める。
    // 影は付けない(銃口は一瞬なので。置いた明かりは部屋の箱で壁の向こうへ漏れないようにする)
    [unroll]
    for (int i = 0; i < POINT_LIGHT_COUNT; ++i)
    {
        float3 toPoint = PointPosition[i].xyz - worldPos;
        toPoint /= max(length(toPoint), 0.001f);
        float pointFacing = saturate(dot(normal, toPoint));
        brightness += PointColor[i].rgb * PointLightReach(i, worldPos) * pointFacing;
    }
    return brightness;
}
