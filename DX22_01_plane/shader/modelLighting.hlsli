// 点の光の数。SceneLighting::kMaxPointLights と同じにすること。
// 0 番は一瞬だけ光るもの(銃口の光・タイトルのランタン)、1 番から後ろはステージに置いた明かり、
// 最後の 1 つは懐中電灯の跳ね返り
#define POINT_LIGHT_COUNT 13

cbuffer LightBuffer : register(b0)
{
    float4 LightDirection;
    float4 LightColor;
    float4 AmbientColor;
    float4 FlashPosition;
    float4 FlashDirection;
    float4 FlashColor;
    float4 FlashParams;         // x = 届く距離、y = 外側の角度の cos、z = 内側の角度の cos、w = 外側の角度の tan
    // ---- 懐中電灯の影 ----
    matrix FlashViewProjection; // ワールド座標 → ライトから見た画面の座標
    float4 ShadowParams;        // x = 影を使うか、y = 面の外側へずらす距離(m)、z = 影の画像の 1 ピクセルの大きさ、w = PCSS を使うか
    // ---- 点の光(銃口の光と、ステージに置いた明かり)----
    float4 PointPosition[POINT_LIGHT_COUNT];  // xyz = 位置、w = 届く距離
    float4 PointColor[POINT_LIGHT_COUNT];     // 0 のときは光っていない
    // 光が届く部屋の箱。影を付けない光なので、そのままだと壁を突き抜けて隣の部屋まで照らしてしまう。
    // 箱の外へ出ると PointBoundsMax.w(m)の幅で消える。PointBoundsMin.w が 0 なら箱を使わない
    float4 PointBoundsMin[POINT_LIGHT_COUNT];
    float4 PointBoundsMax[POINT_LIGHT_COUNT];
    // ---- 懐中電灯の光の模様と弱まり方 ----
    float4 FlashShape;     // x = 芯の半径、y = 輪の位置、z = 輪の太さ、w = うすい広がり(0 = 中心、1 = 外側の角度)
    float4 FlashShape2;    // x = 輪の明るさ、y = ムラ、z = 光が半分に弱まる距離(m)
    // ---- つや ----
    float4 EyePosition;    // xyz = カメラの位置(光の筋のシェーダーの CameraPosition と別の名前にしてある)
    float4 SpecularParams; // x = つやの鋭さ、y = つやの強さ
    // ---- 影のふちの柔らかさ(PCSS)----
    float4 ShadowParams2;  // x = 影の画像の手前の距離、y = 奥の距離、z = ライトの大きさ、w = ぼかす半径の上限(ピクセル)
    // ---- 露出 ----
    float4 ExposureParams; // x = 画面の明るさに掛ける倍率(目の慣れ)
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

// =============================================================================
// 懐中電灯の光の模様
//
// 本物のライトの光は平らな円ではなく、真ん中の明るい芯・反射板の輪・外へうすく広がる光でできている。
// 光の中心からの離れ具合 r(0 = 真ん中、1 = 外側の角度)で明るさを決める。
// r は角度そのものではなく tan で測る(壁に映る円の「半径」に比例するので、模様が壁の上で等間隔になる)
// =============================================================================
float FlashProfile(float r)
{
    float a = r / max(FlashShape.x, 0.001f);
    float core = exp(-a * a);                                         // 芯: 真ん中が 1
    float t = (r - FlashShape.y) / max(FlashShape.z, 0.001f);
    float ring = exp(-t * t) * FlashShape2.x;                         // 輪: r = 輪の位置 で山になる
    float spill = FlashShape.w * (1.0f - smoothstep(0.0f, 1.0f, r));  // うすい広がり
    float edge = 1.0f - smoothstep(0.85f, 1.0f, r);                   // 外側の角度でちょうど 0
    return saturate(core + ring + spill) * edge;
}

// lightToPoint(ライト → その点、長さ 1)が、光の向き flashDir の光にどれだけ照らされるか
float FlashCone(float3 lightToPoint, float3 flashDir)
{
    float result = 0.0f;
    float cosA = dot(lightToPoint, flashDir);
    if (cosA > 0.0f) // ライトの後ろは 0
    {
        float tanA = sqrt(saturate(1.0f - cosA * cosA)) / cosA;
        float r = tanA / max(FlashParams.w, 0.001f);
        if (r < 1.0f)
        {
            // ムラ: 光の向きのまわりの角度で、明るさを少しだけ変える(レンズの傷・反射板のゆがみ)
            float3 helper = abs(flashDir.y) < 0.99f ? float3(0.0f, 1.0f, 0.0f) : float3(1.0f, 0.0f, 0.0f);
            float3 side = normalize(cross(helper, flashDir));
            float3 up = cross(flashDir, side);
            float angle = atan2(dot(lightToPoint, up), dot(lightToPoint, side));
            float wobble = 1.0f + FlashShape2.y * (sin(angle * 7.0f + r * 9.0f) * 0.6f + sin(angle * 13.0f) * 0.4f);
            result = FlashProfile(r) * wobble;
        }
    }
    return result;
}

// ライトからの距離で、光がどれだけ弱まるか。
// 1 / (1 + (距離 / 半分の距離)^2): 本物の光と同じく距離の 2 乗で弱まる。
// +1 があるので、ライトのすぐ前でも無限に明るくならない(距離 = 半分の距離 のとき、ちょうど 0.5)。
// window: 届く距離(FlashParams.x)でなめらかに 0 にする
float FlashAttenuation(float distanceToLight)
{
    float x = distanceToLight / max(FlashParams.x, 0.001f);
    float window = saturate(1.0f - x * x * x * x);
    float d = distanceToLight / max(FlashShape2.z, 0.01f);
    return window * window / (1.0f + d * d);
}

// ピクセルごとに 0〜1 のばらばらな値(Interleaved Gradient Noise)。
// 少ない点数で調べるとき、ピクセルごとに調べ方をずらすと縞模様が目立たない
float InterleavedGradientNoise(float2 pixel)
{
    return frac(52.9829189f * frac(dot(pixel, float2(0.06711056f, 0.00583715f))));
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

// =============================================================================
// PCSS(Percentage-Closer Soft Shadows)
//
// 本物の影は、物に近い所はくっきり、物から離れるほどぼける(ライトに大きさがあるため)。
//   1. この点の周りの影の画像を調べ、光をさえぎっている物の平均の距離を求める
//   2. 「さえぎる物 → この点」の距離が長いほど、ぼける幅を広くする
//   3. その幅で比べて平均する(PCF)
// 調べる 16 点(Poisson ディスク)はピクセルごとに回し、少ない点数でも縞模様にならないようにする
// =============================================================================
static const float2 kPoisson16[16] = {
    float2(-0.94201624f, -0.39906216f), float2( 0.94558609f, -0.76890725f),
    float2(-0.09418410f, -0.92938870f), float2( 0.34495938f,  0.29387760f),
    float2(-0.91588581f,  0.45771432f), float2(-0.81544232f, -0.87912464f),
    float2(-0.38277543f,  0.27676845f), float2( 0.97484398f,  0.75648379f),
    float2( 0.44323325f, -0.97511554f), float2( 0.53742981f, -0.47373420f),
    float2(-0.26496911f, -0.41893023f), float2( 0.79197514f,  0.19090188f),
    float2(-0.24188840f,  0.99706507f), float2(-0.81409955f,  0.91437590f),
    float2( 0.19984126f,  0.78641367f), float2( 0.14383161f, -0.14100790f) };

// 影の画像の深度(0〜1、遠近でゆがんでいる)→ ライトからの本当の距離(m)
float LinearShadowDepth(float d)
{
    float n = ShadowParams2.x;
    float f = ShadowParams2.y;
    return n * f / (f - d * (f - n));
}

float FlashShadowPCSS(float3 worldPos, float3 normal, float2 pixel)
{
    float lit = 1.0f;
    float2 uv;
    float depth;
    if (!ToShadowMap(worldPos + normal * ShadowParams.y, uv, depth))
    {
        return lit;
    }
    float texel = ShadowParams.z;
    float mapSize = 1.0f / texel;
    float lightSize = ShadowParams2.z;
    float receiver = LinearShadowDepth(depth); // この点のライトからの距離

    float s, c;
    sincos(InterleavedGradientNoise(pixel) * 6.2831853f, s, c);

    // ---- 1. 光をさえぎっている物の平均の距離 ----
    float searchRadius = max(lightSize * (receiver - ShadowParams2.x) / receiver, texel * 2.0f);
    float blockerSum = 0.0f;
    float blockerCount = 0.0f;
    [unroll]
    for (int i = 0; i < 16; ++i)
    {
        float2 offset = float2(kPoisson16[i].x * c - kPoisson16[i].y * s, kPoisson16[i].x * s + kPoisson16[i].y * c);
        float2 p = saturate(uv + offset * searchRadius);
        float d = ShadowMap.Load(int3(p * (mapSize - 1.0f), 0)); // 比べずに、深度をそのまま読む
        if (d < depth)
        {
            blockerSum += LinearShadowDepth(d);
            blockerCount += 1.0f;
        }
    }
    // 何もさえぎっていなければ 1 のまま(光の当たる所は、ここで比べずに済むので軽い)
    if (blockerCount > 0.5f)
    {
        // ---- 2. ぼける幅: さえぎる物から離れるほど広い ----
        float blocker = blockerSum / blockerCount;
        float radius = clamp(lightSize * (receiver - blocker) / max(blocker, 0.001f), texel, texel * ShadowParams2.w);

        // ---- 3. その幅で比べて平均する ----
        lit = 0.0f;
        [unroll]
        for (int j = 0; j < 16; ++j)
        {
            float2 offset = float2(kPoisson16[j].x * c - kPoisson16[j].y * s, kPoisson16[j].x * s + kPoisson16[j].y * c);
            lit += ShadowMap.SampleCmpLevelZero(ShadowSampler, uv + offset * radius, depth);
        }
        lit /= 16.0f;
    }
    return lit;
}

// =============================================================================
// 面の明るさ(物の色に掛ける)と、つや(物の色を掛けずに足す)
//
// つや(Blinn-Phong): ライトへの向きと目への向きのちょうど間(h)が、面の向きに近いほど光る。
// Fresnel: 面を斜めから見るほど強く反射する(床を遠くまで見ると光って見えるのはこれ)。
// つやは物の色に関係なく、光の色で光る(茶色い木でも、つやは白っぽい)ので、明るさとは別に返す
// =============================================================================
float3 BlinnPhong(float3 normal, float3 toLight, float3 toEye, float shininess)
{
    float3 h = normalize(toLight + toEye);
    // 鋭いつやほど狭く・明るく(全体の光の量が同じになるように (n+8)/(8π) を掛ける)
    float normalization = (shininess + 8.0f) / 25.1327f;
    float spec = normalization * pow(saturate(dot(normal, h)), shininess);
    float fresnel = 0.04f + 0.96f * pow(1.0f - saturate(dot(h, toEye)), 5.0f);
    return spec * fresnel;
}

float3 GetModelLighting(float3 worldNormal, float3 worldPos, float2 pixel, out float3 specular)
{
    float3 normal = normalize(worldNormal);
    float3 toLight = normalize(-LightDirection.xyz);
    float diffuse = saturate(dot(normal, toLight));
    float3 brightness = AmbientColor.rgb + LightColor.rgb * diffuse;
    specular = 0.0f;

    float3 toEye = normalize(EyePosition.xyz - worldPos);
    float shininess = max(SpecularParams.x, 1.0f);

    float3 fromLight = worldPos - FlashPosition.xyz;
    float distanceToLight = length(fromLight);
    float3 lightToSurface = fromLight / max(distanceToLight, 0.001f);
    float3 flashDir = normalize(FlashDirection.xyz);

    float cone = FlashCone(lightToSurface, flashDir);
    float rangeFactor = FlashAttenuation(distanceToLight);
    float facing = saturate(dot(normal, -lightToSurface));

    // 光の円すいの中で、さえぎる物がなければ照らす
    // (HLSL の ? : は両方を計算してしまうので、if で円すいの外は影を調べないようにする)
    float shadow = 1.0f;
    if (cone > 0.0f && facing > 0.0f)
    {
        if (ShadowParams.w > 0.5f)
        {
            shadow = FlashShadowPCSS(worldPos, normal, pixel);
        }
        else
        {
            shadow = FlashShadowSoft(worldPos, normal);
        }
        float3 flashLight = FlashColor.rgb * (cone * rangeFactor * facing * shadow);
        brightness += flashLight;
        specular += flashLight * BlinnPhong(normal, -lightToSurface, toEye, shininess) * SpecularParams.y;
    }

    // 点の光(銃口の光・ステージの明かり・懐中電灯の跳ね返り): 全方向へ。距離の 2 乗でなめらかに弱める。
    // 影は付けない(銃口は一瞬なので。置いた明かりは部屋の箱で壁の向こうへ漏れないようにする)。
    // つやも少しだけ付ける(磨いた床にランタンが映り込む)
    [unroll]
    for (int i = 0; i < POINT_LIGHT_COUNT; ++i)
    {
        float3 toPoint = PointPosition[i].xyz - worldPos;
        toPoint /= max(length(toPoint), 0.001f);
        float pointFacing = saturate(dot(normal, toPoint));
        float3 pointLight = PointColor[i].rgb * (PointLightReach(i, worldPos) * pointFacing);
        brightness += pointLight;
        specular += pointLight * BlinnPhong(normal, toPoint, toEye, shininess) * (SpecularParams.y * 0.5f);
    }
    return brightness;
}

// 明るさだけでいい所のために、前の名前も残す(つやは捨てる)
float3 GetModelBrightness(float3 worldNormal, float3 worldPos)
{
    float3 unused;
    return GetModelLighting(worldNormal, worldPos, float2(0.0f, 0.0f), unused);
}

// =============================================================================
// 露出とトーンマップ(ACES の近似)
// 明るさに露出(目の慣れ)を掛け、1.0 を超える明るさ(ライトを近くで当てた壁)が白く飛ばず、
// 少しずつ頭打ちになるようにして 0〜1 に収める。ピクセルシェーダーの最後に通す
// =============================================================================
float3 ToneMap(float3 color)
{
    float3 x = max(color, 0.0f) * ExposureParams.x;
    return saturate((x * (2.51f * x + 0.03f)) / (x * (2.43f * x + 0.59f) + 0.14f));
}
