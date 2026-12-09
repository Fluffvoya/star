#include "asset/shader_variants.hpp"

#include "asset_binary.hpp"

#include <algorithm>
#include <array>
#include <cstdint>

namespace star {
namespace {

using serialization::ArchiveError;
using serialization::ArchiveErrorCode;

constexpr std::array magic{std::byte{'S'}, std::byte{'V'}, std::byte{'A'}, std::byte{'R'}};
constexpr std::size_t variant_size = 20;

auto error(ArchiveErrorCode code) { return std::unexpected(ArchiveError{code, "/ShaderVariants"}); }

} // namespace

std::expected<std::vector<std::byte>, ArchiveError> writeShaderVariants(std::span<const MaterialVariantKey> input) try {
    if (input.size() > UINT32_MAX) {
        return error(ArchiveErrorCode::InvalidInput);
    }
    std::vector<MaterialVariantKey> variants(input.begin(), input.end());
    std::ranges::sort(variants);
    const auto duplicates = std::ranges::unique(variants);
    variants.erase(duplicates.begin(), duplicates.end());
    std::vector<std::byte> output(magic.begin(), magic.end());
    asset_binary::appendUInt32(output, 1);
    asset_binary::appendUInt32(output, static_cast<std::uint32_t>(variants.size()));
    for (const auto &[shader, state] : variants) {
        if (!shader.isValid() || state.blend > MaterialBlendMode::Transparent ||
            state.shading > MaterialShadingModel::Unlit) {
            return error(ArchiveErrorCode::InvalidInput);
        }
        const auto bytes = std::as_bytes(std::span(shader.getBytes()));
        output.insert(output.end(), bytes.begin(), bytes.end());
        output.push_back(static_cast<std::byte>(state.blend));
        output.push_back(static_cast<std::byte>(state.shading));
        output.push_back(static_cast<std::byte>(state.double_sided));
        output.push_back(static_cast<std::byte>(state.depth_test));
    }
    return output;
} catch (...) {
    return error(ArchiveErrorCode::OperationFailed);
}

std::expected<std::vector<MaterialVariantKey>, ArchiveError> readShaderVariants(std::span<const std::byte> bytes) try {
    if (bytes.size() < 12 || !std::ranges::equal(bytes.first(4), magic)) {
        return error(ArchiveErrorCode::InvalidInput);
    }
    bytes = bytes.subspan(4);
    if (asset_binary::takeUInt32(bytes) != 1) {
        return error(ArchiveErrorCode::UnsupportedVersion);
    }
    const auto count = *asset_binary::takeUInt32(bytes);
    if (bytes.size() % variant_size != 0 || count != bytes.size() / variant_size) {
        return error(ArchiveErrorCode::InvalidInput);
    }
    std::vector<MaterialVariantKey> result;
    result.reserve(count);
    for (std::uint32_t i = 0; i < count; ++i) {
        std::array<std::uint8_t, 16> identity{};
        std::ranges::transform(bytes.first(identity.size()), identity.begin(), [](std::byte value) {
            return std::to_integer<std::uint8_t>(value);
        });
        const auto blend = static_cast<MaterialBlendMode>(bytes[16]);
        const auto shading = static_cast<MaterialShadingModel>(bytes[17]);
        const auto shader = Guid::fromBytes(identity);
        if (!shader.isValid() || blend > MaterialBlendMode::Transparent || shading > MaterialShadingModel::Unlit ||
            bytes[18] > std::byte{1} || bytes[19] > std::byte{1}) {
            return error(ArchiveErrorCode::InvalidInput);
        }
        const MaterialVariantKey variant{shader, {blend, shading, bytes[18] != std::byte{}, bytes[19] != std::byte{}}};
        if (!result.empty() && variant <= result.back()) {
            return error(ArchiveErrorCode::InvalidInput);
        }
        result.push_back(variant);
        bytes = bytes.subspan(variant_size);
    }
    return result;
} catch (...) {
    return error(ArchiveErrorCode::OperationFailed);
}

} // namespace star
