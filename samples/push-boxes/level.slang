struct BoxConstants {
    float4 x;
    float4 y;
    float4 z;
    float4 translation;
    float4 normalX;
    float4 normalY;
    float4 normalZ;
    float4 color;
};

[[vk::push_constant]] ConstantBuffer<BoxConstants> box;

struct VertexInput {
    float3 position : POSITION;
    float3 normal : NORMAL;
};

struct VertexOutput {
    float4 position : SV_Position;
    float3 normal : NORMAL;
    float3 color : COLOR0;
};

[shader("vertex")]
VertexOutput vertexMain(VertexInput input) {
    VertexOutput output;
    output.position = input.position.x * box.x + input.position.y * box.y +
                      input.position.z * box.z + box.translation;
    output.normal = input.normal.x * box.normalX.xyz + input.normal.y * box.normalY.xyz +
                    input.normal.z * box.normalZ.xyz;
    output.color = box.color.rgb;
#ifdef STAR_D3D11
    output.position.y = -output.position.y;
#endif
    return output;
}

[shader("fragment")]
float4 fragmentMain(VertexOutput input) : SV_Target {
    const float lighting = 0.35F + 0.65F * saturate(dot(normalize(input.normal), normalize(float3(-0.4F, 0.8F, 0.45F))));
    return float4(input.color * lighting, 1.0F);
}
