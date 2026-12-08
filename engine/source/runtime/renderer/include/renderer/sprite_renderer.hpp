#pragma once

#include "renderer/sprite_mesh.hpp"
#include "rhi/rhi.hpp"

#include <cstddef>
#include <memory>

namespace star::renderer {

class STAR_RENDERER_API SpriteGeometry final {
  public:
    SpriteGeometry(SpriteGeometry &&) noexcept;
    SpriteGeometry &operator=(SpriteGeometry &&) noexcept;
    ~SpriteGeometry();

  private:
    friend class SpriteRenderer;
    struct Impl;
    explicit SpriteGeometry(std::unique_ptr<Impl> impl);
    std::unique_ptr<Impl> m_impl;
};

struct SpriteView {
    math::Vec2 origin;
    math::Vec2 size;
};

class STAR_RENDERER_API SpriteRenderer final {
  public:
    // The device must outlive this renderer and all uploaded geometry. Use from the device owner thread.
    [[nodiscard]] static std::expected<SpriteRenderer, rhi::DeviceError>
    create(rhi::Device &device, rhi::TextureFormat target_format, std::span<const std::uint32_t> vertex_spirv,
           std::span<const std::uint32_t> fragment_spirv);

    [[nodiscard]] static std::expected<SpriteRenderer, rhi::DeviceError>
    create(rhi::Device &device, rhi::TextureFormat target_format, std::span<const std::uint32_t> vertex_spirv,
           std::span<const std::uint32_t> fragment_spirv, rhi::FilterMode atlas_filter);

    SpriteRenderer(SpriteRenderer &&) noexcept;
    SpriteRenderer &operator=(SpriteRenderer &&) noexcept;
    ~SpriteRenderer();

    // Upload an RGBA8 page outside an active render pass. The returned ID can be used as SpriteStyle::texture.
    [[nodiscard]] std::expected<std::uint32_t, rhi::DeviceError> addAtlas(std::uint32_t width, std::uint32_t height,
                                                                          std::span<const std::byte> pixels);
    [[nodiscard]] std::expected<SpriteGeometry, rhi::DeviceError> upload(const SpriteMesh &mesh);

    // Record inside a pass with the target format given to create(). Atlas pages belong to this renderer.
    [[nodiscard]] std::expected<void, rhi::DeviceError> draw(rhi::CommandList &commands, const SpriteGeometry &geometry,
                                                             SpriteView view, math::Vec2 offset = {}) const;

  private:
    struct Impl;
    explicit SpriteRenderer(std::unique_ptr<Impl> impl);
    std::unique_ptr<Impl> m_impl;
};

} // namespace star::renderer
