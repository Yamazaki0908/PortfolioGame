#include "staticModelShared.hlsli"
#include "modelLighting.hlsli"

Texture2D g_Texture : register(t0);
SamplerState g_SamplerState : register(s0);

float4 main(MODEL_PS_IN input) : SV_Target
{
    float4 surface =
        g_Texture.Sample(g_SamplerState, input.tex) * input.col;
    // 明るさは物の色に掛け、つやは物の色に関係なく足す。最後に露出とトーンマップで 0〜1 に収める
    float3 specular;
    float3 brightness = GetModelLighting(
        input.worldNormal, input.worldPos, input.pos.xy, specular);
    return float4(ToneMap(surface.rgb * brightness + specular), surface.a);
}
