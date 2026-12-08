#pragma once

#include "rhi/rhi.hpp"

#include <optional>

namespace star::rhi {

class PresentationDevice : public Device {
  public:
    using Device::destroy;
    std::expected<BufferHandle, DeviceError> createBuffer(const BufferDesc &) override {
        return std::unexpected(DeviceError::Unsupported);
    }
    std::expected<TextureHandle, DeviceError> createTexture(const TextureDesc &) override {
        return std::unexpected(DeviceError::Unsupported);
    }
    std::expected<void, DeviceError> writeBuffer(BufferHandle, std::span<const std::byte>, std::uint64_t) override {
        return std::unexpected(DeviceError::Unsupported);
    }
    std::expected<void, DeviceError> readBuffer(BufferHandle, std::span<std::byte>, std::uint64_t) override {
        return std::unexpected(DeviceError::Unsupported);
    }
    std::expected<SamplerHandle, DeviceError> createSampler(const SamplerDesc &) override {
        return std::unexpected(DeviceError::Unsupported);
    }
    std::expected<TextureViewHandle, DeviceError> createTextureView(const TextureViewDesc &) override {
        return std::unexpected(DeviceError::Unsupported);
    }
    std::expected<BindGroupLayoutHandle, DeviceError> createBindGroupLayout(const BindGroupLayoutDesc &) override {
        return std::unexpected(DeviceError::Unsupported);
    }
    std::expected<BindGroupHandle, DeviceError> createBindGroup(const BindGroupDesc &) override {
        return std::unexpected(DeviceError::Unsupported);
    }
    std::expected<void, DeviceError> destroy(BufferHandle) noexcept override {
        return std::unexpected(DeviceError::InvalidHandle);
    }
    std::expected<void, DeviceError> destroy(TextureHandle) noexcept override {
        return std::unexpected(DeviceError::InvalidHandle);
    }
    std::expected<void, DeviceError> destroy(SamplerHandle) noexcept override {
        return std::unexpected(DeviceError::InvalidHandle);
    }
    std::expected<void, DeviceError> destroy(TextureViewHandle) noexcept override {
        return std::unexpected(DeviceError::InvalidHandle);
    }
    std::expected<void, DeviceError> destroy(BindGroupLayoutHandle) noexcept override {
        return std::unexpected(DeviceError::InvalidHandle);
    }
    std::expected<void, DeviceError> destroy(BindGroupHandle) noexcept override {
        return std::unexpected(DeviceError::InvalidHandle);
    }
    bool isAlive(BufferHandle) const noexcept override { return false; }
};

class PresentationCommandList : public CommandList {
  public:
    void barrier(std::span<const BufferBarrier> buffers, std::span<const TextureBarrier> textures) noexcept override {
        if (!buffers.empty() || !textures.empty()) {
            m_error = DeviceError::Unsupported;
        }
    }
    void writeTimestamp(std::uint32_t) noexcept override { m_error = DeviceError::Unsupported; }
    void pushConstants(const void *, std::uint32_t size) noexcept override {
        if (size != 0) {
            m_error = DeviceError::Unsupported;
        }
    }
    void bindVertexBuffer(BufferHandle, std::uint64_t) noexcept override { m_error = DeviceError::Unsupported; }
    void bindIndexBuffer(BufferHandle, std::uint64_t, bool) noexcept override { m_error = DeviceError::Unsupported; }
    void drawIndexed(std::uint32_t, std::uint32_t, std::uint32_t, std::int32_t, std::uint32_t) noexcept override {
        m_error = DeviceError::Unsupported;
    }
    void copyBufferToTexture(BufferHandle, TextureHandle) noexcept override { m_error = DeviceError::Unsupported; }
    void copyTextureToBuffer(TextureHandle, BufferHandle) noexcept override { m_error = DeviceError::Unsupported; }
    void copyBuffer(BufferHandle, BufferHandle, std::uint64_t) noexcept override { m_error = DeviceError::Unsupported; }

    [[nodiscard]] std::optional<DeviceError> getError() const noexcept { return m_error; }
    void resetError() noexcept { m_error.reset(); }

  protected:
    std::optional<DeviceError> m_error;
};

} // namespace star::rhi
