#include "test_support.hpp"

#include "renderer/sprite_renderer.hpp"
#include "rhi/d3d11.hpp"
#include "rhi/vulkan.hpp"

#include <array>
#include <filesystem>
#include <fstream>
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

} // namespace

int main(int argc, char **argv) {
    try {
        using namespace star::renderer;
        using namespace star::rhi;

        const bool basic = argc == 4 && std::string_view(argv[3]) == "--d3d11";
        STAR_CHECK(basic || argc == 3 || (argc == 4 && std::string_view(argv[3]) == "--validation"));
        const bool validation = !basic && argc == 4;
        auto device = basic ? createD3D11Device() : createVulkanDevice({.enableValidation = validation});
        if (!basic && !device && device.error() == DeviceError::BackendUnavailable && !validation) {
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
