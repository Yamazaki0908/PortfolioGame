cbuffer LightBuffer : register(b0)
{
    float4 LightDirection;
    float4 LightColor;
    float4 AmbientColor;
    float4 FlashPosition;
    float4 FlashDirection;
    float4 FlashColor;
    float4 FlashParams;
};

float3 GetModelBrightness(float3 worldNormal, float3 worldPos)
{
    float3 normal = normalize(worldNormal);
    float3 toLight = normalize(-LightDirection.xyz);
    float diffuse = saturate(dot(normal, toLight));
    float3 brightness = AmbientColor.rgb + LightColor.rgb * diffuse;

    float3 fromLight = worldPos - FlashPosition.xyz;
    float distanceToLight = length(fromLight);
    float3 lightToSurface = fromLight / max(distanceToLight, 0.001f);
    float3 flashDir = normalize(FlashDirection.xyz);

    float cone = smoothstep(
        FlashParams.y, FlashParams.z,
        dot(lightToSurface, flashDir));
    float rangeFactor = saturate(
        1.0f - distanceToLight / max(FlashParams.x, 0.001f));
    float facing = saturate(dot(normal, -lightToSurface));

    brightness += FlashColor.rgb * cone * rangeFactor * facing;
    return brightness;
}
