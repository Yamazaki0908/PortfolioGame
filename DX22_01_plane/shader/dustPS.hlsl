// 懐中電灯の光の中に漂うほこりの粒(DustMotes)のピクセルシェーダー。
// ぼかした丸の画像 × 頂点の色(CPU で決めた、その粒が照らされている明るさ)を、加算合成で重ねる
#include "common.hlsl"

Texture2D g_Texture : register(t0);
SamplerState g_SamplerState : register(s0);

float4 main(in PS_IN input) : SV_Target
{
    float glow = g_Texture.Sample(g_SamplerState, input.tex).r;
    return float4(input.col.rgb * glow, 1.0f);
}
