#include "test_support.hpp"

#include "renderer/sprite_renderer.hpp"
#include "rhi/d3d11.hpp"
#include "rhi/d3d12.hpp"
#include "rhi/vulkan.hpp"

#include <array>
#include <filesystem>
#include <fstream>
#include <utility>
#include <vector>

namespace {

constexpr std::uint32_t size = 8;

std::vector<std::uint32_t> loadShader(const std::filesystem::path &path) {
    std::ifstream stream(path, std::ios::binary | std::ios::ate);
    const auto bytes = static_cast<std::streamoff>(stream.tellg());
    if (bytes <= 0 || bytes % sizeof(std::uint32_t) != 0) {
        return {};
    }
    std::vector<std::uint32_t> words(static_cast<std::size_t>(bytes) / sizeof(std::uint32_t));
    stream.seekg(0);
    stream.read(reinterpret_cast<char *>(words.data()), bytes);
    return stream ? std::move(words) : std::vector<std::uint32_t>{};
}

void checkResampling(star::rhi::Device &device, std::span<const std::uint32_t> vertex,
                     std::span<const std::uint32_t> fragment) {
    using namespace star::rhi;
    using star::renderer::SpriteVertex;
    // Neither the upload nor the readback has room for D3D12 row padding.
    constexpr std::array<std::uint32_t, 6> pattern{0xff0000ff, 0xff00ff00, 0xffff0000,
                                                   0xff00ffff, 0xffffff00, 0xffff00ff};
    constexpr auto sampled = TextureUsage::Sampled;
    constexpr auto target = TextureUsage::RenderTarget | sampled;
    const auto source =
        device.createTexture({.width = 3, .height = 2, .usage = sampled | TextureUsage::CopyDestination});
    const auto middle = device.createTexture({.width = 3, .height = 2, .usage = target});
    const auto output = device.createTexture({.width = 3, .height = 2, .usage = target | TextureUsage::CopySource});
    const auto depth = device.createTexture(
        {.width = 3, .height = 2, .format = TextureFormat::D24UnormS8Uint, .usage = TextureUsage::DepthStencil});
    STAR_CHECK(source && middle && output && depth && !device.createTextureView({*depth}));
    STAR_CHECK(!device.createTexture({.width = 0, .height = 2, .usage = target}));
    const auto sampler = device.createSampler({FilterMode::Nearest, FilterMode::Nearest});
    const std::array slots{BindGroupLayoutEntry{0, BindingType::CombinedImageSampler}};
    const auto group_layout = device.createBindGroupLayout({slots});
    STAR_CHECK(sampler && group_layout);
    const auto make_group = [&](TextureHandle texture) {
        const auto view = device.createTextureView({texture});
        STAR_CHECK(view);
        const std::array entries{BindGroupEntry{0, *view, *sampler}};
        const auto group = device.createBindGroup({*group_layout, entries});
        STAR_CHECK(group);
        return std::pair{*view, *group};
    };
    const auto [first_view, first] = make_group(*source);
    const auto [second_view, second] = make_group(*middle);
    const std::array groups{*group_layout};
    const auto layout = device.createPipelineLayout({groups, 16});
    const auto vs = device.createShaderModule(
        ShaderModuleDesc::fromWords(ShaderStage::Vertex, vertex, "VS", device.getCapabilities()));
    const auto ps = device.createShaderModule(
        ShaderModuleDesc::fromWords(ShaderStage::Fragment, fragment, "PS", device.getCapabilities()));
    STAR_CHECK(vs && ps && layout);
    constexpr std::array attrs{VertexAttribute{0, VertexFormat::Float2, offsetof(SpriteVertex, position)},
                               VertexAttribute{1, VertexFormat::Float2, offsetof(SpriteVertex, uv)},
                               VertexAttribute{2, VertexFormat::Float4, offsetof(SpriteVertex, tint)}};
    const std::array inputs{VertexBufferLayout{sizeof(SpriteVertex), attrs}};
    constexpr std::array colors{TextureFormat::Rgba8Unorm};
    const auto pipeline = device.createGraphicsPipeline({.layout = *layout,
                                                         .vertex_shader = *vs,
                                                         .fragment_shader = *ps,
                                                         .vertex_buffers = inputs,
                                                         .depth_test = true,
                                                         .depth_write = true,
                                                         .depth_compare = CompareOp::Less,
                                                         .color_formats = colors,
                                                         .has_depth = true});
    STAR_CHECK(pipeline);
    const std::array triangle{SpriteVertex{{0, 0}, {0, 0}, {1, 1, 1, 1}}, SpriteVertex{{2, 0}, {2, 0}, {1, 1, 1, 1}},
                              SpriteVertex{{0, 2}, {0, 2}, {1, 1, 1, 1}}};
    const auto vertices = device.createBuffer({sizeof(triangle), BufferUsage::Vertex, MemoryType::Upload});
    const auto upload = device.createBuffer({sizeof(pattern), BufferUsage::CopySource, MemoryType::Upload});
    const auto readback = device.createBuffer({sizeof(pattern), BufferUsage::CopyDestination, MemoryType::Readback});
    STAR_CHECK(vertices && upload && readback);
    STAR_CHECK(device.writeBuffer(*vertices, std::as_bytes(std::span(triangle))));
    STAR_CHECK(device.writeBuffer(*upload, std::as_bytes(std::span(pattern))));
    const auto list = device.beginCommandList(QueueType::Graphics);
    STAR_CHECK(list && !device.destroy(*source));
    auto &cmd = **list;
    const std::array barriers{TextureBarrier{*source, TextureState::Undefined, TextureState::CopyDestination}};
    cmd.barrier({}, barriers);
    cmd.copyBufferToTexture(*upload, *source);
    const auto draw = [&](CommandList &pass, TextureHandle color, BindGroupHandle group) {
        pass.beginRenderPass({.color_target = color, .depth_target = *depth});
        pass.bindGraphicsPipeline(*pipeline, std::array{group});
        pass.bindVertexBuffer(*vertices);
        constexpr std::array constants{2.f, 2.f, -1.f, -1.f};
        pass.pushConstants(constants.data(), sizeof(constants));
        pass.draw(3);
        pass.endRenderPass();
    };
    draw(cmd, *middle, first);
    draw(cmd, *output, second);
    cmd.copyTextureToBuffer(*output, *readback);
    const std::array lists{*list};
    STAR_CHECK(device.submit(QueueType::Graphics, lists, {}));
    std::array<std::uint32_t, 6> pixels{};
    STAR_CHECK(device.readBuffer(*readback, std::as_writable_bytes(std::span(pixels))));
    STAR_CHECK(pixels == pattern);

    STAR_CHECK(device.destroy(*source) && !device.isAlive(*source));
    const auto replacement = device.createTexture({.width = 3, .height = 2, .usage = target});
    STAR_CHECK(replacement && *replacement != *source && !device.destroy(*source));
    const auto retry = device.beginCommandList(QueueType::Graphics);
    STAR_CHECK(retry);
    draw(**retry, *middle, first);
    const auto rejected = device.submit(QueueType::Graphics, std::array{*retry}, {});
    STAR_CHECK(!rejected && rejected.error() == DeviceError::InvalidHandle);
    STAR_CHECK(device.destroy(first) && device.destroy(second));
    STAR_CHECK(device.destroy(first_view) && device.destroy(second_view) && device.destroy(*sampler));
    STAR_CHECK(device.destroy(*middle) && device.destroy(*depth) && device.destroy(*output) &&
               device.destroy(*replacement));
    STAR_CHECK(device.destroy(*vertices) && device.destroy(*upload) && device.destroy(*readback));
    STAR_CHECK(device.destroy(*pipeline) && device.destroy(*layout) && device.destroy(*group_layout));
    STAR_CHECK(device.destroy(*vs) && device.destroy(*ps));
}

} // namespace

int main(int argc, char **argv) {
    try {
        using namespace star::renderer;
        using namespace star::rhi;

        const bool basic = argc == 4 && std::string_view(argv[3]) == "--d3d11";
        const bool d3d12 = argc == 4 && std::string_view(argv[3]) == "--d3d12";
        STAR_CHECK(basic || d3d12 || argc == 3 || (argc == 4 && std::string_view(argv[3]) == "--validation"));
        const bool validation = !basic && !d3d12 && argc == 4;
        auto device = basic   ? createD3D11Device()
                      : d3d12 ? createD3D12Device()
                              : createVulkanDevice({.enableValidation = validation});
        if (!basic && !d3d12 && !device && device.error() == DeviceError::BackendUnavailable && !validation) {
            return 77;
        }
        STAR_CHECK(device);
        STAR_CHECK((*device)->getCapabilities().basic == basic);
        if (basic) {
            STAR_CHECK(!(*device)->beginCommandList(QueueType::Compute));
            STAR_CHECK(!(*device)->createShaderModule({ShaderStage::Vertex, {}, "Invalid"}));
            auto buffer = (*device)->createBuffer({16, BufferUsage::Vertex, MemoryType::Upload, "Generation"});
            STAR_CHECK(buffer && (*device)->destroy(*buffer) && !(*device)->isAlive(*buffer));
            STAR_CHECK(!(*device)->destroy(*buffer));
        }
        if (validation) {
            STAR_CHECK((*device)->getCapabilities().supportsValidation);
        }
        const auto vertex = loadShader(argv[1]);
        const auto fragment = loadShader(argv[2]);
        if (d3d12) {
            STAR_CHECK((*device)->getCapabilities().supportsDxbc);
            checkResampling(**device, vertex, fragment);
        }
        auto renderer = SpriteRenderer::create(**device, TextureFormat::Rgba8Unorm, vertex, fragment);
        STAR_CHECK(renderer);

        constexpr std::array<std::uint8_t, 8> red_blue{255, 0, 0, 255, 0, 0, 255, 255};
        constexpr std::array<std::uint8_t, 4> green{0, 255, 0, 255};
        STAR_CHECK(!renderer->addAtlas(2, 2, std::as_bytes(std::span(red_blue))));
        const auto first = renderer->addAtlas(2, 1, std::as_bytes(std::span(red_blue)));
        const auto second = renderer->addAtlas(1, 1, std::as_bytes(std::span(green)));
        STAR_CHECK(first && second && *first != *second);

        auto red = atlasRegion(2, 1, {0, 0, 1, 1});
        auto blue = atlasRegion(2, 1, {1, 0, 1, 1});
        STAR_CHECK(red && blue);
        const Sprite one{{0, 0}, {3, 3}, {*red, {1, 1, 1, 1}, *first, 0}};
        const Sprite two{{3, 0}, {3, 3}, {*blue, {1, 1, 1, 1}, *first, 0}};
        const Sprite three{{2, 2}, {3, 3}, {{}, {1, 1, 1, 0.5F}, *second, 0}, 1};
        const auto mesh = buildSpriteMesh(std::array{three, one, two});
        STAR_CHECK(mesh && mesh->draws.size() == 2);
        const auto geometry = renderer->upload(*mesh);
        STAR_CHECK(geometry);

        const auto target = (*device)->createTexture(
            {.width = size,
             .height = size,
             .usage = TextureUsage::RenderTarget | TextureUsage::Sampled | TextureUsage::CopySource,
             .debugName = "Sprite Test Target"});
        const auto readback = (*device)->createBuffer(
            {size * size * 4U, BufferUsage::CopyDestination, MemoryType::Readback, "Sprite Test Readback"});
        STAR_CHECK(target && readback);
        const auto commands = (*device)->beginCommandList(QueueType::Graphics);
        STAR_CHECK(commands);
        (*commands)->beginRenderPass({.color_target = *target, .debugName = "Sprite Test Pass"});
        STAR_CHECK(renderer->draw(**commands, *geometry, {{}, {size, size}}, {1, 1}));
        (*commands)->endRenderPass();
        (*commands)->copyTextureToBuffer(*target, *readback);
        const std::array lists{*commands};
        STAR_CHECK((*device)->submit(QueueType::Graphics, lists, {}));
        std::array<std::uint8_t, size * size * 4> pixels{};
        STAR_CHECK((*device)->readBuffer(*readback, std::as_writable_bytes(std::span(pixels))));
        const auto colorAt = [&pixels](std::uint32_t x, std::uint32_t y) {
            const std::size_t index = (y * size + x) * 4U;
            return std::array{pixels[index], pixels[index + 1], pixels[index + 2]};
        };
        STAR_CHECK((colorAt(1, 1) == std::array{std::uint8_t{255}, std::uint8_t{0}, std::uint8_t{0}}));
        STAR_CHECK((colorAt(6, 1) == std::array{std::uint8_t{0}, std::uint8_t{0}, std::uint8_t{255}}));
        const auto blend = colorAt(4, 3);
        STAR_CHECK(blend[0] == 0 && blend[1] >= 127 && blend[1] <= 129 && blend[2] >= 127 && blend[2] <= 129);
        STAR_CHECK(colorAt(0, 7)[0] == 0 && colorAt(0, 7)[1] == 0 && colorAt(0, 7)[2] == 0);
        STAR_CHECK((*device)->waitIdle());
        std::cout << "Sprite batches rendered on " << (*device)->getDeviceName() << '\n';
        return 0;
    } catch (const std::exception &error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
