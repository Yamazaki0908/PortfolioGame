#include "staticModelShared.hlsli"
#include "modelLighting.hlsli"

Texture2D g_Texture : register(t0);
SamplerState g_SamplerState : register(s0);

float4 main(MODEL_PS_IN input) : SV_Target
{
    float4 surface =
        g_Texture.Sample(g_SamplerState, input.tex) * input.col;
    float3 brightness = GetModelBrightness(
        input.worldNormal, input.worldPos);
    return float4(surface.rgb * brightness, surface.a);
}
