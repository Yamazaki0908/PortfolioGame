#include "staticModelShared.hlsli"
#include "modelLighting.hlsli"

float4 main(MODEL_PS_IN input) : SV_Target
{
    float3 brightness = GetModelBrightness(
        input.worldNormal, input.worldPos);
    return float4(input.col.rgb * brightness, input.col.a);
}
