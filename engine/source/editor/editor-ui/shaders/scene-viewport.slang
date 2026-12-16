struct GridVertex {
    float4 position : POSITION;
    float3 color : COLOR0;
};

struct GridFragment {
    float4 position : SV_Position;
    float3 color : COLOR0;
};

[shader("vertex")]
GridFragment vertexMain(GridVertex vertex) {
#ifdef STAR_D3D11
    vertex.position.y = -vertex.position.y;
#endif
    return {vertex.position, vertex.color};
}

[shader("fragment")]
float4 fragmentMain(GridFragment fragment) : SV_Target {
    return float4(fragment.color, 1.0F);
}
