#include "staticModelShared.hlsli"
#include "modelLighting.hlsli"

float4 main(MODEL_PS_IN input) : SV_Target
{
    // 明るさは物の色に掛け、つやは物の色に関係なく足す。最後に露出とトーンマップで 0〜1 に収める
    float3 specular;
    float3 brightness = GetModelLighting(
        input.worldNormal, input.worldPos, input.pos.xy, specular);
    return float4(ToneMap(input.col.rgb * brightness + specular), input.col.a);
}
