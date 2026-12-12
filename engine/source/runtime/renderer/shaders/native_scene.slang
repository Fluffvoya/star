struct Triangle {
    float4 position[3];
    float4 color[3];
};

ConstantBuffer<Triangle> triangle;

struct Vertex {
    float4 position : SV_Position;
    float4 color : COLOR0;
};

[shader("vertex")]
Vertex vertexMain(uint index : SV_VertexID) {
    Vertex output;
    output.position = triangle.position[index];
    output.color = triangle.color[index];
    return output;
}

[shader("fragment")]
float4 fragmentMain(Vertex input) : SV_Target {
#ifdef STAR_MASKED
    if (input.color.a < 0.5) {
        discard;
    }
#endif
    return input.color;
}
