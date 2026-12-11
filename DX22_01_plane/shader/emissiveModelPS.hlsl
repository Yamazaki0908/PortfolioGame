// 自分で光る部品(ランタンの炎など)のピクセルシェーダー。
// ライトは使わず、テクスチャの色 × EmissiveTint をそのまま出す。加算合成で重ねるので、
// 黒い所は何も足されず、炎の形の所だけが光って見える。
#include "staticModelShared.hlsli"

Texture2D g_Texture : register(t0);
SamplerState g_SamplerState : register(s0);

cbuffer EmissiveBuffer : register(b1)
{
    float4 EmissiveTint; // rgb = 光の色と強さ(0 なら光らない)
};

float4 main(MODEL_PS_IN input) : SV_Target
{
    float3 color = g_Texture.Sample(g_SamplerState, input.tex).rgb * EmissiveTint.rgb;
    return float4(color, 1.0f);
}
