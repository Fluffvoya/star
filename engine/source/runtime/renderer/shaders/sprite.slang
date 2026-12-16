struct SpriteConstants {
    float2 scale;
    float2 bias;
};

[[vk::push_constant]] ConstantBuffer<SpriteConstants> view;
[[vk::binding(0, 0)]] Sampler2D atlas;

struct SpriteInput {
    float2 position : POSITION;
    float2 uv : TEXCOORD0;
    float4 tint : COLOR0;
};

struct SpriteOutput {
    float4 position : SV_Position;
    float2 uv : TEXCOORD0;
    float4 tint : COLOR0;
};

[shader("vertex")]
SpriteOutput vertexMain(SpriteInput input) {
    SpriteOutput output;
    output.position = float4(input.position * view.scale + view.bias, 0.0F, 1.0F);
#ifdef STAR_D3D11
    output.position.y = -output.position.y;
#endif
    output.uv = input.uv;
    output.tint = input.tint;
    return output;
}

[shader("fragment")]
float4 fragmentMain(SpriteOutput input) : SV_Target {
    return atlas.Sample(input.uv) * input.tint;
}

[shader("fragment")]
float4 fragmentMsdf(SpriteOutput input) : SV_Target {
    float3 sampleValue = atlas.Sample(input.uv).rgb;
    float distance = max(min(sampleValue.r, sampleValue.g), min(max(sampleValue.r, sampleValue.g), sampleValue.b));
    float coverage = saturate((distance - 0.5F) / max(fwidth(distance), 0.02F) + 0.5F);
    return float4(input.tint.rgb, input.tint.a * coverage);
}
