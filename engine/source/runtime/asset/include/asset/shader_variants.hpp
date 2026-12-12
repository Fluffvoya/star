#pragma once

#include "asset/material.hpp"

#include <array>
#include <cstddef>
#include <expected>
#include <span>
#include <string_view>
#include <vector>

namespace star {

struct ShaderBinary {
    Guid guid;
    std::string_view filename;
};

inline constexpr std::array native_scene_shaders{
    ShaderBinary{
        Guid::fromBytes({0x88, 0x31, 0x29, 0xf9, 0xe1, 0xd1, 0x45, 0x18, 0xb9, 0x2f, 0x24, 0x41, 0xc2, 0x34, 0x8a, 1}),
        "scene-vertex"},
    ShaderBinary{
        Guid::fromBytes({0x88, 0x31, 0x29, 0xf9, 0xe1, 0xd1, 0x45, 0x18, 0xb9, 0x2f, 0x24, 0x41, 0xc2, 0x34, 0x8a, 2}),
        "scene-fragment"},
    ShaderBinary{
        Guid::fromBytes({0x88, 0x31, 0x29, 0xf9, 0xe1, 0xd1, 0x45, 0x18, 0xb9, 0x2f, 0x24, 0x41, 0xc2, 0x34, 0x8a, 3}),
        "scene-masked"}};
inline constexpr std::array forward_spirv{
    ShaderBinary{
        Guid::fromBytes({0xfe, 0xed, 0xc3, 0x14, 0x77, 0x0a, 0x42, 0x75, 0x87, 0x1a, 0xbe, 0xc3, 0x02, 0xe0, 0xde, 1}),
        "forward-vertex.spv"},
    ShaderBinary{
        Guid::fromBytes({0xfe, 0xed, 0xc3, 0x14, 0x77, 0x0a, 0x42, 0x75, 0x87, 0x1a, 0xbe, 0xc3, 0x02, 0xe0, 0xde, 2}),
        "forward-fragment.spv"},
    ShaderBinary{
        Guid::fromBytes({0xfe, 0xed, 0xc3, 0x14, 0x77, 0x0a, 0x42, 0x75, 0x87, 0x1a, 0xbe, 0xc3, 0x02, 0xe0, 0xde, 3}),
        "forward-unlit.spv"},
    ShaderBinary{
        Guid::fromBytes({0xfe, 0xed, 0xc3, 0x14, 0x77, 0x0a, 0x42, 0x75, 0x87, 0x1a, 0xbe, 0xc3, 0x02, 0xe0, 0xde, 4}),
        "forward-cluster.spv"}};

inline constexpr Guid builtin_forward_shader =
    Guid::fromBytes({0x6c, 0xab, 0x94, 0x91, 0x13, 0xd2, 0x4a, 0x3d, 0xb5, 0xbb, 0x89, 0xea, 0xdb, 0x57, 0x76, 0x9b});
inline constexpr Guid shader_variant_manifest_guid =
    Guid::fromBytes({0x67, 0x9b, 0xee, 0x47, 0x60, 0xbc, 0x48, 0x5b, 0xb7, 0x3e, 0xcf, 0x8f, 0xe5, 0x38, 0x8b, 0x0f});

// A project fragment stores the SPIR-V length in little endian, then SPIR-V and native code.
[[nodiscard]] inline std::span<const std::byte> fragmentCode(std::span<const std::byte> bytes, bool native) {
    if (bytes.size() < 8 || std::string_view(reinterpret_cast<const char *>(bytes.data()), 4) != "SFS1") {
        return {};
    }
    std::uint32_t size = 0;
    for (unsigned i = 0; i < 4; ++i) {
        size |= std::to_integer<std::uint32_t>(bytes[4 + i]) << (8 * i);
    }
    if (size > bytes.size() - 8 || size % 4 != 0) {
        return {};
    }
    return native ? bytes.subspan(8 + static_cast<std::size_t>(size)) : bytes.subspan(8, size);
}

[[nodiscard]] STAR_ASSET_API std::expected<std::vector<std::byte>, serialization::ArchiveError>
writeShaderVariants(std::span<const MaterialVariantKey> variants);

[[nodiscard]] STAR_ASSET_API std::expected<std::vector<MaterialVariantKey>, serialization::ArchiveError>
readShaderVariants(std::span<const std::byte> bytes);

} // namespace star
