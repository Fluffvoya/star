struct CullConstants {
    uint bounds_index;
    uint draw_index;
    uint draw_count;
    uint vertex_count;
};

struct CullResources {
    ByteAddressBuffer bounds;
    RWByteAddressBuffer draws;
};

[[vk::push_constant]] ConstantBuffer<CullConstants> cull : register(b0);
ParameterBlock<CullResources> metal_cull_resources;

void emitDraw(ByteAddressBuffer bounds, RWByteAddressBuffer draws, uint index) {
    const float4 sphere = asfloat(bounds.Load4(index * 16));
    const float3 center = sphere.xyz;
    const float radius = sphere.w;
    const bool visible = all(center + radius >= float3(-1.0F, -1.0F, 0.0F)) &&
                         all(center - radius <= float3(1.0F, 1.0F, 1.0F));
    draws.Store4(index * 16, uint4(cull.vertex_count, visible ? 1 : 0, 0, 0));
}

[shader("compute")]
[numthreads(64, 1, 1)]
void cullMain(uint3 id : SV_DispatchThreadID) {
    if (id.x >= cull.draw_count) {
        return;
    }
    __target_switch {
    case metal:
        emitDraw(metal_cull_resources.bounds, metal_cull_resources.draws, id.x);
    default:
        ByteAddressBuffer bounds = ResourceDescriptorHeap[cull.bounds_index];
        RWByteAddressBuffer draws = ResourceDescriptorHeap[cull.draw_index];
        emitDraw(bounds, draws, id.x);
    }
}
