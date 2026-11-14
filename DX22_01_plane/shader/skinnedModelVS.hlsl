// スキンメッシュの頂点シェーダー
// 頂点ごとに「最大 4 本の骨の番号」と「それぞれの重み」を持っていて、
// 骨のスキン行列を重みで混ぜた行列で、頂点と法線を動かす。
#include "common.hlsl"
#include "staticModelShared.hlsli"

// 骨のスキン行列(SkinnedModel が毎フレーム送る。最大 128 本)
cbuffer BoneBuffer : register(b3)
{
    matrix Bones[128];
};

struct SKINNED_VS_IN
{
    float3 pos : POSITION0;
    float3 nrm : NORMAL0;
    float4 col : COLOR0;
    float2 tex : TEXCOORD0;
    uint4 bones : BLENDINDICES0;  // どの骨に引っぱられるか(4 本まで)
    float4 weights : BLENDWEIGHT0; // それぞれどれくらい引っぱられるか(合計 1)
};

MODEL_PS_IN main(SKINNED_VS_IN input)
{
    // 4 本の骨の行列を、重みの割合で混ぜる
    matrix skin =
        Bones[input.bones.x] * input.weights.x +
        Bones[input.bones.y] * input.weights.y +
        Bones[input.bones.z] * input.weights.z +
        Bones[input.bones.w] * input.weights.w;

    // 骨で動かした後の位置と法線(モデル空間)
    float4 skinnedPosition = mul(float4(input.pos, 1.0f), skin);
    float3 skinnedNormal = mul(input.nrm, (float3x3)skin);

    // ここから先は普通のモデルと同じ(ワールド → ビュー → プロジェクション)
    MODEL_PS_IN output;
    matrix wvp = mul(World, View);
    wvp = mul(wvp, Projection);
    output.pos = mul(skinnedPosition, wvp);
    output.col = input.col;
    output.tex = input.tex;
    output.worldNormal = mul(skinnedNormal, (float3x3)World);
    output.worldPos = mul(skinnedPosition, World).xyz;
    return output;
}
