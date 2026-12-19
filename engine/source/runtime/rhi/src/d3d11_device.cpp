#include "rhi/d3d11.hpp"
#ifdef _WIN32
#include "resource_pool.hpp"
#include <SDL3/SDL_video.h>
#include <algorithm>
#include <cstring>
#include <d3d11_4.h>
#include <d3dcompiler.h>
#include <dxgi1_3.h>
#include <mutex>
#include <string>
#include <thread>
#include <variant>
#include <wrl/client.h>

namespace star::rhi {
namespace {
using Microsoft::WRL::ComPtr;
template <class T = void> using Result = std::expected<T, DeviceError>;
constexpr auto invalid = std::unexpected(DeviceError::InvalidDescriptor);
constexpr auto stale = std::unexpected(DeviceError::InvalidHandle);
constexpr auto failure = std::unexpected(DeviceError::BackendFailure);
constexpr auto unsupported = std::unexpected(DeviceError::Unsupported);
constexpr auto stateError = std::unexpected(DeviceError::InvalidState);
struct Buffer {
    ComPtr<ID3D11Buffer> gpu;
    std::vector<std::byte> host;
    BufferDesc desc{};
};
struct Texture {
    ComPtr<ID3D11Texture2D> gpu;
    ComPtr<ID3D11RenderTargetView> color;
    ComPtr<ID3D11DepthStencilView> depth;
    TextureDesc desc{};
    bool back = false;
    UINT pitch() const { return desc.width * (desc.format == TextureFormat::R8Unorm ? 1 : 4); }
};
struct Chain {
    ComPtr<IDXGISwapChain1> swap;
    SwapchainInfo info{};
    TextureHandle image;
    Texture back_buffer;
    bool vsync = false;
};
struct Shader {
    ComPtr<ID3D11VertexShader> vs;
    ComPtr<ID3D11PixelShader> ps;
    ComPtr<ID3D11ShaderReflection> reflection;
    std::vector<std::byte> bytes;
};
using Entries = std::vector<BindGroupLayoutEntry>;
struct Layout {
    std::vector<BindGroupLayoutHandle> groups;
    UINT size;
};
struct Group {
    BindGroupLayoutHandle layout;
    std::vector<BindGroupEntry> entries;
};
struct Slot {
    UINT group, binding, reg, sampler;
    bool vertex;
    BindingType type;
};
struct Pipeline {
    ComPtr<ID3D11VertexShader> vs;
    ComPtr<ID3D11PixelShader> ps;
    ComPtr<ID3D11InputLayout> input;
    ComPtr<ID3D11RasterizerState> raster;
    ComPtr<ID3D11BlendState> blend;
    ComPtr<ID3D11DepthStencilState> depth;
    ComPtr<ID3D11Buffer> constants;
    Layout layout;
    std::vector<Slot> slots;
    UINT stride = 0;
    D3D11_PRIMITIVE_TOPOLOGY topology{};
};
struct EndPass {};
struct Bind {
    GraphicsPipelineHandle pipeline;
    size_t offset, count;
};
struct Vertex {
    BufferHandle buffer;
    UINT offset;
};
struct Index {
    BufferHandle buffer;
    UINT offset;
    bool wide;
};
struct Draw {
    UINT count, instances, first, start;
    INT base;
    bool indexed;
};
struct Upload {
    BufferHandle src;
    TextureHandle dst;
};
struct Download {
    TextureHandle src;
    BufferHandle dst;
};
struct Copy {
    BufferHandle src, dst;
    UINT bytes;
};
struct Constants {
    size_t offset, size;
};
using Command = std::variant<RenderPassBeginInfo, EndPass, D3D11_VIEWPORT, D3D11_RECT, Bind, Vertex, Index, Draw,
                             Upload, Download, Copy, Constants>;
class List final : public CommandList {
  public:
    std::vector<Command> stream;
    // Offsets survive vector growth. Retain capacity between submissions.
    std::vector<BindGroupHandle> bindings;
    std::vector<std::byte> constants;
    std::optional<DeviceError> error;
    bool active = false;
    template <class T> void record(T cmd) noexcept {
        try {
            stream.emplace_back(std::move(cmd));
        } catch (...) {
            error = DeviceError::OutOfMemory;
        }
    }
    void barrier(std::span<const BufferBarrier>, std::span<const TextureBarrier>) noexcept override {}
    void beginDebugMarker(std::string_view) noexcept override {}
    void endDebugMarker() noexcept override {}
    void writeTimestamp(uint32_t) noexcept override { error = DeviceError::Unsupported; }
    void beginRenderPass(const RenderPassBeginInfo &d) noexcept override {
        auto pass = d;
        pass.debugName = {};
        record(pass);
    }
    void endRenderPass() noexcept override { record(EndPass{}); }
    void setViewport(float x, float y, float w, float h) noexcept override { record(D3D11_VIEWPORT{x, y, w, h, 0, 1}); }
    void setScissor(int32_t x, int32_t y, uint32_t w, uint32_t h) noexcept override {
        record(D3D11_RECT{x, y, static_cast<LONG>(x + w), static_cast<LONG>(y + h)});
    }
    void bindGraphicsPipeline(GraphicsPipelineHandle p, std::span<const BindGroupHandle> groups) noexcept override {
        try {
            const auto offset = bindings.size();
            bindings.insert(bindings.end(), groups.begin(), groups.end());
            record(Bind{p, offset, groups.size()});
        } catch (...) {
            error = DeviceError::OutOfMemory;
        }
    }
    void pushConstants(const void *data, uint32_t size) noexcept override {
        if (!size)
            return;
        if (!data || size > 65536) {
            error = DeviceError::InvalidDescriptor;
            return;
        }
        auto ptr = static_cast<const std::byte *>(data);
        try {
            const auto offset = constants.size();
            constants.insert(constants.end(), ptr, ptr + size);
            record(Constants{offset, size});
        } catch (...) {
            error = DeviceError::OutOfMemory;
        }
    }
    void bindVertexBuffer(BufferHandle b, uint64_t off) noexcept override {
        if (off > UINT_MAX)
            error = DeviceError::InvalidDescriptor;
        record(Vertex{b, UINT(off)});
    }
    void bindIndexBuffer(BufferHandle b, uint64_t off, bool wide) noexcept override {
        if (off > UINT_MAX)
            error = DeviceError::InvalidDescriptor;
        record(Index{b, UINT(off), wide});
    }
    void draw(uint32_t n, uint32_t i, uint32_t first, uint32_t start) noexcept override {
        record(Draw{n, i, first, start, 0, false});
    }
    void drawIndexed(uint32_t n, uint32_t i, uint32_t first, int32_t base, uint32_t start) noexcept override {
        record(Draw{n, i, first, start, base, true});
    }
    void copyBufferToTexture(BufferHandle b, TextureHandle t) noexcept override { record(Upload{b, t}); }
    void copyTextureToBuffer(TextureHandle t, BufferHandle b) noexcept override { record(Download{t, b}); }
    void copyBuffer(BufferHandle a, BufferHandle b, uint64_t n) noexcept override {
        if (n > UINT_MAX)
            error = DeviceError::InvalidDescriptor;
        record(Copy{a, b, UINT(n)});
    }
};

bool has(BufferUsage usage, BufferUsage bit) { return (usage & bit) != BufferUsage::None; }
bool has(TextureUsage usage, TextureUsage bit) { return (UINT(usage) & UINT(bit)) != 0; }

class BasicDevice final : public Device {
    ComPtr<ID3D11Device5> m_device;
    ComPtr<ID3D11DeviceContext4> m_context;
    ComPtr<IDXGIFactory2> m_factory;
    Capabilities m_caps{};
    std::string m_name;
    void *m_window = nullptr;
    ResourcePool<Buffer, BufferHandle> m_buffers;
    ResourcePool<Texture, TextureHandle> m_textures;
    ResourcePool<ComPtr<ID3D11ShaderResourceView>, TextureViewHandle> m_views;
    ResourcePool<ComPtr<ID3D11SamplerState>, SamplerHandle> m_samplers;
    ResourcePool<Shader, ShaderModuleHandle> m_shaders;
    ResourcePool<Entries, BindGroupLayoutHandle> m_entries;
    ResourcePool<Group, BindGroupHandle> m_groups;
    ResourcePool<Layout, PipelineLayoutHandle> m_layouts;
    ResourcePool<Pipeline, GraphicsPipelineHandle> m_pipelines;
    ResourcePool<Chain, SwapchainHandle> m_chains;
    std::mutex m_mutex;
    std::vector<std::unique_ptr<List>> m_lists;
    uint64_t m_serial = 0;

  public:
    Result<> init(const DeviceCreateInfo &info) {
        ComPtr<ID3D11Device> device;
        ComPtr<ID3D11DeviceContext> context;
        constexpr D3D_FEATURE_LEVEL level = D3D_FEATURE_LEVEL_11_0;
        if (FAILED(D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr,
                                     info.enableValidation ? D3D11_CREATE_DEVICE_DEBUG : 0, &level, 1,
                                     D3D11_SDK_VERSION, &device, nullptr, &context)) ||
            FAILED(device.As(&m_device)) || FAILED(context.As(&m_context)))
            return std::unexpected(DeviceError::BackendUnavailable);
        ComPtr<IDXGIDevice> dxgi;
        ComPtr<IDXGIAdapter> adapter;
        DXGI_ADAPTER_DESC desc{};
        if (FAILED(device.As(&dxgi)) || FAILED(dxgi->GetAdapter(&adapter)) ||
            FAILED(adapter->GetParent(IID_PPV_ARGS(&m_factory))) || FAILED(adapter->GetDesc(&desc)))
            return failure;
        char name[512]{};
        WideCharToMultiByte(CP_UTF8, 0, desc.Description, -1, name, sizeof(name), nullptr, nullptr);
        m_name = std::string("D3D11 Basic / ") + name;
        m_window = info.native_window;
        m_caps.supportsPresentation = m_window != nullptr;
        m_caps.supportsValidation = info.enableValidation;
        m_caps.basic = true;
        m_caps.supportsDxbc = true;
        return {};
    }
    const Capabilities &getCapabilities() const noexcept override { return m_caps; }
    std::string_view getDeviceName() const noexcept override { return m_name; }
    Result<BufferHandle> createBuffer(const BufferDesc &d) override try {
        if (!d.size || d.size > UINT_MAX || d.usage == BufferUsage::None)
            return invalid;
        if (has(d.usage, BufferUsage::Storage) || has(d.usage, BufferUsage::Indirect))
            return unsupported;
        Buffer b;
        b.desc = d;
        b.desc.debugName = {};
        if (d.memory != MemoryType::GpuOnly)
            b.host.resize(d.size);
        D3D11_BUFFER_DESC desc{};
        desc.ByteWidth = UINT(d.size);
        if (has(d.usage, BufferUsage::Vertex))
            desc.BindFlags |= D3D11_BIND_VERTEX_BUFFER;
        if (has(d.usage, BufferUsage::Index))
            desc.BindFlags |= D3D11_BIND_INDEX_BUFFER;
        if (has(d.usage, BufferUsage::Constant)) {
            if (d.size > 65536 || d.size % 16 || desc.BindFlags)
                return invalid;
            desc.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
        }
        if (desc.BindFlags || d.memory == MemoryType::GpuOnly) {
            if (FAILED(m_device->CreateBuffer(&desc, nullptr, &b.gpu)))
                return failure;
        }
        return m_buffers.emplace(std::move(b));
    } catch (...) {
        return std::unexpected(DeviceError::OutOfMemory);
    }
    Result<> writeBuffer(BufferHandle h, std::span<const std::byte> bytes, uint64_t off) override {
        auto b = m_buffers.get(h);
        if (!b)
            return stale;
        if (b->desc.memory != MemoryType::Upload)
            return unsupported;
        if (off > b->host.size() || bytes.size() > b->host.size() - off)
            return invalid;
        std::copy(bytes.begin(), bytes.end(), b->host.begin() + off);
        if (b->gpu)
            m_context->UpdateSubresource(b->gpu.Get(), 0, nullptr, b->host.data(), 0, 0);
        return {};
    }
    Result<> readBuffer(BufferHandle h, std::span<std::byte> bytes, uint64_t off) override {
        auto b = m_buffers.get(h);
        if (!b)
            return stale;
        if (b->desc.memory != MemoryType::Readback)
            return unsupported;
        if (off > b->host.size() || bytes.size() > b->host.size() - off)
            return invalid;
        std::copy_n(b->host.begin() + off, bytes.size(), bytes.begin());
        return {};
    }
    Result<TextureHandle> createTexture(const TextureDesc &d) override {
        if (!d.width || !d.height || d.width > 16384 || d.height > 16384)
            return invalid;
        if (d.depth != 1 || d.mipLevels != 1 || d.arrayLayers != 1 || d.memory != MemoryType::GpuOnly ||
            has(d.usage, TextureUsage::Storage))
            return unsupported;
        constexpr DXGI_FORMAT formats[] = {DXGI_FORMAT_R8_UNORM, DXGI_FORMAT_R8G8B8A8_UNORM, DXGI_FORMAT_B8G8R8A8_UNORM,
                                           DXGI_FORMAT_D24_UNORM_S8_UINT};
        D3D11_TEXTURE2D_DESC desc{d.width, d.height, 1, 1, formats[UINT(d.format)], {1, 0}, D3D11_USAGE_DEFAULT,
                                  0,       0,        0};
        if (has(d.usage, TextureUsage::RenderTarget))
            desc.BindFlags |= D3D11_BIND_RENDER_TARGET;
        if (has(d.usage, TextureUsage::DepthStencil))
            desc.BindFlags |= D3D11_BIND_DEPTH_STENCIL;
        if (has(d.usage, TextureUsage::Sampled))
            desc.BindFlags |= D3D11_BIND_SHADER_RESOURCE;
        Texture t;
        t.desc = d;
        t.desc.debugName = {};
        if (FAILED(m_device->CreateTexture2D(&desc, nullptr, &t.gpu)))
            return failure;
        if (has(d.usage, TextureUsage::RenderTarget) &&
            FAILED(m_device->CreateRenderTargetView(t.gpu.Get(), nullptr, &t.color)))
            return failure;
        if (has(d.usage, TextureUsage::DepthStencil) &&
            FAILED(m_device->CreateDepthStencilView(t.gpu.Get(), nullptr, &t.depth)))
            return failure;
        return m_textures.emplace(std::move(t));
    }
    Result<TextureViewHandle> createTextureView(const TextureViewDesc &d) override {
        auto t = m_textures.get(d.texture);
        if (!t)
            return stale;
        ComPtr<ID3D11ShaderResourceView> view;
        if (!has(t->desc.usage, TextureUsage::Sampled) ||
            FAILED(m_device->CreateShaderResourceView(t->gpu.Get(), nullptr, &view)))
            return invalid;
        return m_views.emplace(std::move(view));
    }
    Result<SamplerHandle> createSampler(const SamplerDesc &d) override {
        constexpr D3D11_TEXTURE_ADDRESS_MODE modes[] = {D3D11_TEXTURE_ADDRESS_WRAP, D3D11_TEXTURE_ADDRESS_CLAMP,
                                                        D3D11_TEXTURE_ADDRESS_MIRROR};
        D3D11_SAMPLER_DESC desc{};
        desc.AddressU = modes[UINT(d.address_u)];
        desc.AddressV = modes[UINT(d.address_v)];
        desc.AddressW = modes[UINT(d.address_w)];
        desc.Filter = static_cast<D3D11_FILTER>((UINT(d.min_filter) << 4) | (UINT(d.mag_filter) << 2));
        desc.ComparisonFunc = D3D11_COMPARISON_NEVER;
        desc.MaxLOD = D3D11_FLOAT32_MAX;
        ComPtr<ID3D11SamplerState> sampler;
        if (FAILED(m_device->CreateSamplerState(&desc, &sampler)))
            return failure;
        return m_samplers.emplace(std::move(sampler));
    }
    Result<ShaderModuleHandle> createShaderModule(const ShaderModuleDesc &d) override try {
        Shader s;
        auto ptr = d.dxbc.data();
        auto n = d.dxbc.size();
        if (n < 32 || std::memcmp(ptr, "DXBC", 4) ||
            FAILED(
                D3DReflect(ptr, n, IID_ID3D11ShaderReflection, reinterpret_cast<void **>(s.reflection.GetAddressOf()))))
            return invalid;
        if (d.stage == ShaderStage::Vertex) {
            if (FAILED(m_device->CreateVertexShader(ptr, n, nullptr, &s.vs)))
                return invalid;
            s.bytes.assign(ptr, ptr + n);
        } else if (d.stage == ShaderStage::Fragment) {
            if (FAILED(m_device->CreatePixelShader(ptr, n, nullptr, &s.ps)))
                return invalid;
        } else
            return unsupported;
        return m_shaders.emplace(std::move(s));
    } catch (...) {
        return std::unexpected(DeviceError::OutOfMemory);
    }
    Result<BindGroupLayoutHandle> createBindGroupLayout(const BindGroupLayoutDesc &d) override try {
        for (auto &e : d.entries) {
            if (e.type == BindingType::StorageBuffer || e.visibility == ShaderStage::Compute)
                return unsupported;
            if (std::ranges::count(d.entries, e.binding, &BindGroupLayoutEntry::binding) != 1)
                return invalid;
        }
        return m_entries.emplace(Entries(d.entries.begin(), d.entries.end()));
    } catch (...) {
        return std::unexpected(DeviceError::OutOfMemory);
    }
    Result<BindGroupHandle> createBindGroup(const BindGroupDesc &d) override try {
        auto entries = m_entries.get(d.layout);
        if (!entries)
            return stale;
        if (entries->size() != d.entries.size())
            return invalid;
        for (auto &e : *entries) {
            auto it = std::ranges::find(d.entries, e.binding, &BindGroupEntry::binding);
            if (it == d.entries.end())
                return invalid;
            if (e.type == BindingType::UniformBuffer) {
                auto b = m_buffers.get(it->buffer);
                if (!b)
                    return stale;
                if (!has(b->desc.usage, BufferUsage::Constant) || it->offset || (it->size && it->size != b->desc.size))
                    return invalid;
            } else if (!m_views.contains(it->texture_view) || !m_samplers.contains(it->sampler))
                return stale;
        }
        return m_groups.emplace(Group{d.layout, {d.entries.begin(), d.entries.end()}});
    } catch (...) {
        return std::unexpected(DeviceError::OutOfMemory);
    }
    Result<PipelineLayoutHandle> createPipelineLayout(const PipelineLayoutDesc &d) override try {
        if (d.bindless_buffers || d.push_constant_size > 65536 || d.push_constant_size % 16)
            return unsupported;
        for (auto h : d.bind_groups)
            if (!m_entries.contains(h))
                return stale;
        return m_layouts.emplace(Layout{{d.bind_groups.begin(), d.bind_groups.end()}, d.push_constant_size});
    } catch (...) {
        return std::unexpected(DeviceError::OutOfMemory);
    }

    // Match each stage's ordered layout entries to the registers emitted by FXC.
    Result<> reflect(Pipeline &p, Shader &shader, bool vertex) {
        D3D11_SHADER_DESC desc{};
        if (FAILED(shader.reflection->GetDesc(&desc)))
            return invalid;
        std::vector<UINT> textures, samplers, buffers;
        for (UINT i = 0; i < desc.BoundResources; ++i) {
            D3D11_SHADER_INPUT_BIND_DESC b{};
            if (FAILED(shader.reflection->GetResourceBindingDesc(i, &b)) || b.BindCount != 1)
                return unsupported;
            switch (b.Type) {
            case D3D_SIT_TEXTURE:
                textures.push_back(b.BindPoint);
                break;
            case D3D_SIT_SAMPLER:
                samplers.push_back(b.BindPoint);
                break;
            case D3D_SIT_CBUFFER:
                if (!p.layout.size || b.BindPoint != 0)
                    buffers.push_back(b.BindPoint);
                break;
            default:
                return unsupported;
            }
        }
        size_t image = 0, constant = 0;
        for (UINT i = 0; i < p.layout.groups.size(); ++i) {
            auto entries = m_entries.get(p.layout.groups[i]);
            if (!entries)
                return stale;
            for (auto &e : *entries) {
                if ((e.visibility == ShaderStage::Vertex) != vertex)
                    continue;
                Slot slot{i, e.binding, 0, 0, vertex, e.type};
                if (e.type == BindingType::UniformBuffer) {
                    if (constant >= buffers.size())
                        return invalid;
                    slot.reg = buffers[constant++];
                } else {
                    if (image >= textures.size() || image >= samplers.size())
                        return invalid;
                    slot.reg = textures[image];
                    slot.sampler = samplers[image++];
                }
                p.slots.push_back(slot);
            }
        }
        if (image != textures.size() || image != samplers.size() || constant != buffers.size())
            return invalid;
        return {};
    }
    Result<GraphicsPipelineHandle> createGraphicsPipeline(const GraphicsPipelineDesc &d) override try {
        auto vs = m_shaders.get(d.vertex_shader), ps = m_shaders.get(d.fragment_shader);
        auto layout = m_layouts.get(d.layout);
        if (!vs || !ps || !layout)
            return stale;
        if (!vs->vs || !ps->ps || d.vertex_buffers.size() > 1 || d.color_formats.size() != 1)
            return invalid;
        Pipeline p;
        p.vs = vs->vs;
        p.ps = ps->ps;
        p.layout = *layout;
        if (auto result = reflect(p, *vs, true); !result)
            return std::unexpected(result.error());
        if (auto result = reflect(p, *ps, false); !result)
            return std::unexpected(result.error());
        if (layout->size) {
            D3D11_BUFFER_DESC bd{
                layout->size, D3D11_USAGE_DYNAMIC, D3D11_BIND_CONSTANT_BUFFER, D3D11_CPU_ACCESS_WRITE, 0, 0};
            if (FAILED(m_device->CreateBuffer(&bd, nullptr, &p.constants)))
                return failure;
        }
        if (!d.vertex_buffers.empty()) {
            auto vb = d.vertex_buffers[0];
            p.stride = vb.stride;
            constexpr DXGI_FORMAT formats[] = {DXGI_FORMAT_R32_FLOAT,       DXGI_FORMAT_R32G32_FLOAT,
                                               DXGI_FORMAT_R32G32B32_FLOAT, DXGI_FORMAT_R32G32B32A32_FLOAT,
                                               DXGI_FORMAT_R8G8B8A8_UNORM,  DXGI_FORMAT_R8G8B8A8_UINT};
            std::vector<D3D11_INPUT_ELEMENT_DESC> inputs;
            for (auto &a : vb.attributes) {
                D3D11_SIGNATURE_PARAMETER_DESC sig{};
                if (a.offset >= vb.stride || FAILED(vs->reflection->GetInputParameterDesc(a.location, &sig)))
                    return invalid;
                inputs.push_back({sig.SemanticName, sig.SemanticIndex, formats[UINT(a.format)], 0, a.offset,
                                  D3D11_INPUT_PER_VERTEX_DATA, 0});
            }
            if (FAILED(m_device->CreateInputLayout(inputs.data(), UINT(inputs.size()), vs->bytes.data(),
                                                   vs->bytes.size(), &p.input)))
                return invalid;
        }
        constexpr D3D11_PRIMITIVE_TOPOLOGY topologies[] = {D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST,
                                                           D3D11_PRIMITIVE_TOPOLOGY_TRIANGLESTRIP,
                                                           D3D11_PRIMITIVE_TOPOLOGY_LINELIST};
        p.topology = topologies[UINT(d.topology)];
        D3D11_RASTERIZER_DESC raster{};
        raster.FillMode = D3D11_FILL_SOLID;
        raster.CullMode = static_cast<D3D11_CULL_MODE>(UINT(d.cull) + 1);
        raster.FrontCounterClockwise = TRUE;
        raster.DepthClipEnable = TRUE;
        raster.ScissorEnable = TRUE;
        D3D11_DEPTH_STENCIL_DESC depth{};
        depth.DepthEnable = d.depth_test;
        depth.DepthWriteMask = d.depth_write ? D3D11_DEPTH_WRITE_MASK_ALL : D3D11_DEPTH_WRITE_MASK_ZERO;
        depth.DepthFunc = static_cast<D3D11_COMPARISON_FUNC>(UINT(d.depth_compare) + 1);
        D3D11_BLEND_DESC blend{};
        blend.RenderTarget[0] = {d.blend == BlendMode::Alpha,
                                 D3D11_BLEND_SRC_ALPHA,
                                 D3D11_BLEND_INV_SRC_ALPHA,
                                 D3D11_BLEND_OP_ADD,
                                 D3D11_BLEND_ONE,
                                 D3D11_BLEND_INV_SRC_ALPHA,
                                 D3D11_BLEND_OP_ADD,
                                 D3D11_COLOR_WRITE_ENABLE_ALL};
        if (FAILED(m_device->CreateRasterizerState(&raster, &p.raster)) ||
            FAILED(m_device->CreateDepthStencilState(&depth, &p.depth)) ||
            FAILED(m_device->CreateBlendState(&blend, &p.blend)))
            return failure;
        return m_pipelines.emplace(std::move(p));
    } catch (...) {
        return std::unexpected(DeviceError::OutOfMemory);
    }

    template <class T, class H> Result<> release(ResourcePool<T, H> &pool, H h) {
        if (!pool.erase(h))
            return stale;
        return {};
    }
    Result<> destroy(BufferHandle h) noexcept override { return release(m_buffers, h); }
    Result<> destroy(TextureViewHandle h) noexcept override { return release(m_views, h); }
    Result<> destroy(SamplerHandle h) noexcept override { return release(m_samplers, h); }
    Result<> destroy(BindGroupLayoutHandle h) noexcept override { return release(m_entries, h); }
    Result<> destroy(PipelineLayoutHandle h) noexcept override { return release(m_layouts, h); }
    Result<> destroy(BindGroupHandle h) noexcept override { return release(m_groups, h); }
    Result<> destroy(GraphicsPipelineHandle h) noexcept override { return release(m_pipelines, h); }
    Result<> destroy(ShaderModuleHandle h) noexcept override { return release(m_shaders, h); }
    Result<> destroy(TextureHandle h) noexcept override {
        auto t = m_textures.get(h);
        if (t && t->back)
            return stateError;
        return release(m_textures, h);
    }
    bool isAlive(BufferHandle h) const noexcept override { return m_buffers.contains(h); }
    bool isAlive(TextureHandle h) const noexcept override { return m_textures.contains(h); }
    Result<SwapchainHandle> createSwapchain(const SwapchainDesc &d) override {
        auto window = static_cast<SDL_Window *>(d.native_window ? d.native_window : m_window);
        if (!window || !d.width || !d.height)
            return invalid;
        auto hwnd = static_cast<HWND>(
            SDL_GetPointerProperty(SDL_GetWindowProperties(window), SDL_PROP_WINDOW_WIN32_HWND_POINTER, nullptr));
        if (!hwnd)
            return invalid;
        DXGI_SWAP_CHAIN_DESC1 desc{};
        desc.Width = d.width;
        desc.Height = d.height;
        desc.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
        desc.SampleDesc.Count = 1;
        desc.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
        desc.BufferCount = 2;
        desc.SwapEffect = DXGI_SWAP_EFFECT_FLIP_DISCARD;
        Chain c;
        c.info = {d.width, d.height, TextureFormat::Bgra8Unorm, 2};
        c.vsync = d.vsync;
        if (FAILED(m_factory->CreateSwapChainForHwnd(m_device.Get(), hwnd, &desc, nullptr, nullptr, &c.swap)))
            return failure;
        return m_chains.emplace(std::move(c));
    }
    Result<SwapchainInfo> getSwapchainInfo(SwapchainHandle h) const noexcept override {
        auto c = m_chains.get(h);
        if (!c)
            return stale;
        return c->info;
    }
    Result<TextureHandle> acquireNextImage(SwapchainHandle h) override {
        auto c = m_chains.get(h);
        if (!c)
            return stale;
        if (c->image.isValid())
            return stateError;
        auto &t = c->back_buffer;
        t.back = true;
        t.desc.width = c->info.width;
        t.desc.height = c->info.height;
        t.desc.format = c->info.format;
        // D3D11 flip chains keep buffer zero stable until ResizeBuffers.
        if (!t.color && (FAILED(c->swap->GetBuffer(0, IID_PPV_ARGS(&t.gpu))) ||
                         FAILED(m_device->CreateRenderTargetView(t.gpu.Get(), nullptr, &t.color))))
            return failure;
        auto image = m_textures.emplace(t);
        if (image)
            c->image = *image;
        return image;
    }
    Result<> resizeSwapchain(SwapchainHandle h, uint32_t w, uint32_t height) override {
        auto c = m_chains.get(h);
        if (!c)
            return stale;
        if (!w || !height)
            return invalid;
        if (c->image.isValid())
            return stateError;
        m_context->ClearState();
        c->back_buffer = {};
        if (FAILED(c->swap->ResizeBuffers(0, w, height, DXGI_FORMAT_UNKNOWN, 0)))
            return failure;
        c->info.width = w;
        c->info.height = height;
        return {};
    }
    Result<> present(SwapchainHandle h) override {
        auto c = m_chains.get(h);
        if (!c)
            return stale;
        if (!c->image.isValid())
            return stateError;
        m_textures.erase(c->image);
        c->image = {};
        if (FAILED(c->swap->Present(c->vsync ? 1 : 0, 0)))
            return failure;
        return {};
    }
    Result<> destroy(SwapchainHandle h) noexcept override {
        auto c = m_chains.get(h);
        if (!c)
            return stale;
        if (c->image.isValid())
            m_textures.erase(c->image);
        return release(m_chains, h);
    }
    void beginFrame() noexcept override {}
    void endFrame() noexcept override {}
    Result<> waitIdle() noexcept override {
        D3D11_QUERY_DESC desc{D3D11_QUERY_EVENT, 0};
        ComPtr<ID3D11Query> q;
        if (FAILED(m_device->CreateQuery(&desc, &q)))
            return failure;
        m_context->End(q.Get());
        m_context->Flush();
        HRESULT hr;
        while ((hr = m_context->GetData(q.Get(), nullptr, 0, D3D11_ASYNC_GETDATA_DONOTFLUSH)) == S_FALSE)
            std::this_thread::yield();
        if (FAILED(hr))
            return failure;
        return {};
    }

  private:
    struct Playback {
        const List *list = nullptr;
        Texture *target = nullptr;
        Pipeline *pipeline = nullptr;
        Vertex vertex{};
        bool index = false;
    };
    Result<> play(Playback &s, const RenderPassBeginInfo &pass) {
        if (s.target)
            return stateError;
        auto t = m_textures.get(pass.color_target);
        auto z = m_textures.get(pass.depth_target);
        if (!t || (pass.depth_target.isValid() && !z))
            return stale;
        if (!t->color || (pass.present_after && !t->back) ||
            (z && (!z->depth || z->desc.width != t->desc.width || z->desc.height != t->desc.height)))
            return invalid;
        s.target = t;
        m_context->OMSetRenderTargets(1, t->color.GetAddressOf(), z ? z->depth.Get() : nullptr);
        if (pass.clear)
            m_context->ClearRenderTargetView(t->color.Get(), pass.clear_color.data());
        if (z)
            m_context->ClearDepthStencilView(z->depth.Get(), D3D11_CLEAR_DEPTH, 1, 0);
        D3D11_VIEWPORT vp{0, 0, float(t->desc.width), float(t->desc.height), 0, 1};
        D3D11_RECT rect{0, 0, LONG(t->desc.width), LONG(t->desc.height)};
        m_context->RSSetViewports(1, &vp);
        m_context->RSSetScissorRects(1, &rect);
        return {};
    }
    Result<> play(Playback &s, EndPass) {
        if (!s.target)
            return stateError;
        m_context->ClearState();
        s = Playback{s.list};
        return {};
    }
    Result<> play(Playback &, const D3D11_VIEWPORT &v) {
        m_context->RSSetViewports(1, &v);
        return {};
    }
    Result<> play(Playback &, const D3D11_RECT &r) {
        m_context->RSSetScissorRects(1, &r);
        return {};
    }
    Result<> play(Playback &s, const Bind &cmd) {
        auto p = m_pipelines.get(cmd.pipeline);
        if (!p)
            return stale;
        if (cmd.count != p->layout.groups.size())
            return invalid;
        for (auto &slot : p->slots) {
            auto g = m_groups.get(s.list->bindings[cmd.offset + slot.group]);
            if (!g)
                return stale;
            if (g->layout != p->layout.groups[slot.group])
                return invalid;
            auto e = std::ranges::find(g->entries, slot.binding, &BindGroupEntry::binding);
            if (e == g->entries.end())
                return invalid;
            if (slot.type == BindingType::UniformBuffer) {
                auto b = m_buffers.get(e->buffer);
                if (!b)
                    return stale;
                if (slot.vertex)
                    m_context->VSSetConstantBuffers(slot.reg, 1, b->gpu.GetAddressOf());
                else
                    m_context->PSSetConstantBuffers(slot.reg, 1, b->gpu.GetAddressOf());
            } else {
                auto view = m_views.get(e->texture_view);
                auto sampler = m_samplers.get(e->sampler);
                if (!view || !sampler)
                    return stale;
                if (slot.vertex) {
                    m_context->VSSetShaderResources(slot.reg, 1, view->GetAddressOf());
                    m_context->VSSetSamplers(slot.sampler, 1, sampler->GetAddressOf());
                } else {
                    m_context->PSSetShaderResources(slot.reg, 1, view->GetAddressOf());
                    m_context->PSSetSamplers(slot.sampler, 1, sampler->GetAddressOf());
                }
            }
        }
        if (s.pipeline != p) {
            s.pipeline = p;
            m_context->IASetPrimitiveTopology(p->topology);
            m_context->IASetInputLayout(p->input.Get());
            m_context->VSSetShader(p->vs.Get(), nullptr, 0);
            m_context->PSSetShader(p->ps.Get(), nullptr, 0);
            m_context->RSSetState(p->raster.Get());
            m_context->OMSetBlendState(p->blend.Get(), nullptr, UINT_MAX);
            m_context->OMSetDepthStencilState(p->depth.Get(), 0);
        }
        return {};
    }
    Result<> play(Playback &s, Constants cmd) {
        const auto data = std::span(s.list->constants).subspan(cmd.offset, cmd.size);
        auto p = s.pipeline;
        if (!p || data.size() != p->layout.size)
            return invalid;
        D3D11_MAPPED_SUBRESOURCE mapped{};
        if (FAILED(m_context->Map(p->constants.Get(), 0, D3D11_MAP_WRITE_DISCARD, 0, &mapped)))
            return failure;
        std::memcpy(mapped.pData, data.data(), data.size());
        m_context->Unmap(p->constants.Get(), 0);
        m_context->VSSetConstantBuffers(0, 1, p->constants.GetAddressOf());
        m_context->PSSetConstantBuffers(0, 1, p->constants.GetAddressOf());
        return {};
    }
    Result<> play(Playback &s, Vertex v) {
        s.vertex = v;
        return {};
    }
    Result<> play(Playback &s, Index i) {
        auto b = m_buffers.get(i.buffer);
        if (!b)
            return stale;
        if (!has(b->desc.usage, BufferUsage::Index) || i.offset >= b->desc.size)
            return invalid;
        m_context->IASetIndexBuffer(b->gpu.Get(), i.wide ? DXGI_FORMAT_R32_UINT : DXGI_FORMAT_R16_UINT, i.offset);
        s.index = true;
        return {};
    }
    Result<> play(Playback &s, Draw d) {
        if (!s.target || !s.pipeline || (d.indexed && !s.index))
            return stateError;
        if (s.pipeline->stride) {
            auto b = m_buffers.get(s.vertex.buffer);
            if (!b)
                return stale;
            if (!has(b->desc.usage, BufferUsage::Vertex) || s.vertex.offset >= b->desc.size)
                return invalid;
            m_context->IASetVertexBuffers(0, 1, b->gpu.GetAddressOf(), &s.pipeline->stride, &s.vertex.offset);
        }
        if (d.indexed)
            m_context->DrawIndexedInstanced(d.count, d.instances, d.first, d.base, d.start);
        else
            m_context->DrawInstanced(d.count, d.instances, d.first, d.start);
        return {};
    }
    Result<> play(Playback &s, Upload u) {
        auto b = m_buffers.get(u.src);
        auto t = m_textures.get(u.dst);
        if (!b || !t)
            return stale;
        if (s.target || !has(t->desc.usage, TextureUsage::CopyDestination) || b->desc.memory != MemoryType::Upload ||
            b->host.size() < size_t(t->pitch()) * t->desc.height)
            return invalid;
        m_context->UpdateSubresource(t->gpu.Get(), 0, nullptr, b->host.data(), t->pitch(), 0);
        return {};
    }
    Result<> play(Playback &s, Download d) {
        auto b = m_buffers.get(d.dst);
        auto t = m_textures.get(d.src);
        if (!b || !t)
            return stale;
        if (s.target || !has(t->desc.usage, TextureUsage::CopySource) || b->desc.memory != MemoryType::Readback ||
            b->host.size() < size_t(t->pitch()) * t->desc.height)
            return invalid;
        D3D11_TEXTURE2D_DESC desc{};
        t->gpu->GetDesc(&desc);
        desc.BindFlags = 0;
        desc.Usage = D3D11_USAGE_STAGING;
        desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
        ComPtr<ID3D11Texture2D> staging;
        if (FAILED(m_device->CreateTexture2D(&desc, nullptr, &staging)))
            return failure;
        m_context->CopyResource(staging.Get(), t->gpu.Get());
        D3D11_MAPPED_SUBRESOURCE mapped{};
        if (FAILED(m_context->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &mapped)))
            return failure;
        for (UINT y = 0; y < desc.Height; ++y)
            std::memcpy(b->host.data() + y * t->pitch(), static_cast<std::byte *>(mapped.pData) + y * mapped.RowPitch,
                        t->pitch());
        m_context->Unmap(staging.Get(), 0);
        return {};
    }
    Result<> play(Playback &s, Copy c) {
        auto a = m_buffers.get(c.src), b = m_buffers.get(c.dst);
        if (!a || !b)
            return stale;
        if (s.target || a == b || !c.bytes || c.bytes > a->desc.size || c.bytes > b->desc.size ||
            !has(a->desc.usage, BufferUsage::CopySource) || !has(b->desc.usage, BufferUsage::CopyDestination))
            return invalid;
        D3D11_BOX box{0, 0, 0, c.bytes, 1, 1};
        if (b->desc.memory == MemoryType::Readback) {
            if (!a->host.empty()) {
                std::copy_n(a->host.begin(), c.bytes, b->host.begin());
                return {};
            }
            D3D11_BUFFER_DESC desc{c.bytes, D3D11_USAGE_STAGING, 0, D3D11_CPU_ACCESS_READ, 0, 0};
            ComPtr<ID3D11Buffer> staging;
            if (FAILED(m_device->CreateBuffer(&desc, nullptr, &staging)))
                return failure;
            m_context->CopySubresourceRegion(staging.Get(), 0, 0, 0, 0, a->gpu.Get(), 0, &box);
            D3D11_MAPPED_SUBRESOURCE mapped{};
            if (FAILED(m_context->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &mapped)))
                return failure;
            std::memcpy(b->host.data(), mapped.pData, c.bytes);
            m_context->Unmap(staging.Get(), 0);
        } else {
            if (b->desc.memory != MemoryType::GpuOnly || has(b->desc.usage, BufferUsage::Constant))
                return unsupported;
            if (a->gpu)
                m_context->CopySubresourceRegion(b->gpu.Get(), 0, 0, 0, 0, a->gpu.Get(), 0, &box);
            else
                m_context->UpdateSubresource(b->gpu.Get(), 0, &box, a->host.data(), 0, 0);
        }
        return {};
    }

  public:
    Result<CommandList *> beginCommandList(QueueType queue) override try {
        if (queue != QueueType::Graphics)
            return unsupported;
        std::lock_guard lock(m_mutex);
        for (auto &list : m_lists)
            if (!list->active) {
                list->active = true;
                return list.get();
            }
        m_lists.push_back(std::make_unique<List>());
        m_lists.back()->active = true;
        return m_lists.back().get();
    } catch (...) {
        return std::unexpected(DeviceError::OutOfMemory);
    }
    Result<SubmitToken> submit(QueueType queue, std::span<CommandList *const> lists,
                               std::span<const SyncPoint> waits) override {
        if (queue != QueueType::Graphics)
            return unsupported;
        std::lock_guard lock(m_mutex);
        for (auto w : waits)
            if (w.token.value > m_serial)
                return stateError;
        if (lists.empty())
            return invalid;
        for (auto cmd : lists) {
            auto it = std::ranges::find_if(m_lists, [&](auto &l) { return l.get() == cmd && l->active; });
            if (it == m_lists.end())
                return stateError;
            auto &list = **it;
            list.active = false;
            Playback playback{&list};
            Result<> result;
            if (list.error)
                result = std::unexpected(*list.error);
            for (auto &item : list.stream) {
                if (!result)
                    break;
                result = std::visit([&](const auto &op) { return play(playback, op); }, item);
            }
            list.stream.clear();
            list.constants.clear();
            list.bindings.clear();
            list.error.reset();
            if (!result || playback.target) {
                m_context->ClearState();
                return std::unexpected(result ? DeviceError::InvalidState : result.error());
            }
        }
        return SubmitToken{++m_serial};
    }
};
} // namespace
Result<std::unique_ptr<Device>> createD3D11Device(const DeviceCreateInfo &info) try {
    auto device = std::make_unique<BasicDevice>();
    if (auto result = device->init(info); !result)
        return std::unexpected(result.error());
    return device;
} catch (...) {
    return std::unexpected(DeviceError::OutOfMemory);
}
} // namespace star::rhi
#else
namespace star::rhi {
std::expected<std::unique_ptr<Device>, DeviceError> createD3D11Device(const DeviceCreateInfo &) {
    return std::unexpected(DeviceError::BackendUnavailable);
}
} // namespace star::rhi
#endif
