#include "staticModelShared.hlsli"

Texture2D g_Texture : register(t0);
SamplerState g_SamplerState : register(s0);

cbuffer LightBuffer : register(b0)
{
    float4 LightDirection;
    float4 LightColor;
    float4 AmbientColor;
};

float4 main(MODEL_PS_IN input) : SV_Target
{
    float4 surface =
        g_Texture.Sample(g_SamplerState, input.tex) * input.col;

    float3 normal = normalize(input.worldNormal);
    float3 toLight = normalize(-LightDirection.xyz);
    float diffuse = saturate(dot(normal, toLight));

    float3 brightness =
        AmbientColor.rgb + LightColor.rgb * diffuse;

    return float4(surface.rgb * brightness, surface.a);
}
