#pragma once

#include "asset/material.hpp"

#include <cstddef>
#include <expected>
#include <span>
#include <vector>

namespace star {

inline constexpr Guid builtin_forward_shader = Guid::fromBytes(
    {0x6c, 0xab, 0x94, 0x91, 0x13, 0xd2, 0x4a, 0x3d, 0xb5, 0xbb, 0x89, 0xea, 0xdb, 0x57, 0x76, 0x9b});
inline constexpr Guid shader_variant_manifest_guid = Guid::fromBytes(
    {0x67, 0x9b, 0xee, 0x47, 0x60, 0xbc, 0x48, 0x5b, 0xb7, 0x3e, 0xcf, 0x8f, 0xe5, 0x38, 0x8b, 0x0f});

[[nodiscard]] STAR_ASSET_API std::expected<std::vector<std::byte>, serialization::ArchiveError>
writeShaderVariants(std::span<const MaterialVariantKey> variants);

[[nodiscard]] STAR_ASSET_API std::expected<std::vector<MaterialVariantKey>, serialization::ArchiveError>
readShaderVariants(std::span<const std::byte> bytes);

} // namespace star
