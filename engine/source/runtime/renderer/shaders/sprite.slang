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
    output.uv = input.uv;
    output.tint = input.tint;
    return output;
}

[shader("fragment")]
float4 fragmentMain(SpriteOutput input) : SV_Target {
    return atlas.Sample(input.uv) * input.tint;
}
