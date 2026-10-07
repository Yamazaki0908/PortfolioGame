#include "common.hlsl"
#include "staticModelShared.hlsli"

MODEL_PS_IN main(VS_IN input)
{
    MODEL_PS_IN output;

    matrix wvp = mul(World, View);
    wvp = mul(wvp, Projection);

    output.pos = mul(input.pos, wvp);
    output.col = input.col;
    output.tex = input.tex;
    output.worldNormal = mul(input.nrm.xyz, (float3x3)World);

    float4 worldPosition = mul(input.pos, World);
    output.worldPos = worldPosition.xyz;

    return output;
}
