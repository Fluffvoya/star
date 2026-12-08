#include "asset/skinned_model.hpp"

#include "asset_binary.hpp"

#include <algorithm>
#include <bit>
#include <cmath>
#include <limits>
#include <new>
#include <numeric>

namespace star {
namespace {

constexpr std::array magic{std::byte{'S'}, std::byte{'S'}, std::byte{'M'}, std::byte{'1'}};
using asset_binary::appendUInt32;
using asset_binary::takeUInt32;

bool finiteColumn(math::Mat4::Vector4 value) {
    return std::isfinite(value.x) && std::isfinite(value.y) && std::isfinite(value.z) && std::isfinite(value.w);
}

bool affine(const math::Mat4 &matrix) {
    return std::ranges::all_of(matrix.columns, finiteColumn) && matrix.columns[0].w == 0.0F &&
           matrix.columns[1].w == 0.0F && matrix.columns[2].w == 0.0F && matrix.columns[3].w == 1.0F;
}

bool validWeights(const SkinWeights &weights, std::size_t palette_size) {
    return std::ranges::all_of(weights.indices, [palette_size](auto index) { return index < palette_size; }) &&
           std::accumulate(weights.weights.begin(), weights.weights.end(), 0U) == 255U;
}

bool validModel(const SkinnedModelAsset &model) {
    if (model.palette.empty() || model.palette.size() > 256 || model.geometry.parts.empty() ||
        model.influences.size() != model.geometry.parts.size() ||
        !std::ranges::all_of(model.palette, [](const auto &joint) { return affine(joint.inverse_bind); })) {
        return false;
    }
    for (std::size_t part = 0; part < model.influences.size(); ++part) {
        if (model.influences[part].size() != model.geometry.parts[part].vertices.size() ||
            !std::ranges::all_of(model.influences[part],
                                 [&](const auto &weights) { return validWeights(weights, model.palette.size()); })) {
            return false;
        }
    }
    return true;
}

math::Vec3 xyz(math::Mat4::Vector4 value) { return {value.x, value.y, value.z}; }

} // namespace

std::expected<std::vector<std::byte>, SkinError> writeSkinnedModel(const SkinnedModelAsset &model) {
    if (!validModel(model)) {
        return std::unexpected(SkinError::InvalidModel);
    }
    try {
        const auto geometry = writeModelAsset(model.geometry);
        if (!geometry || geometry->size() > std::numeric_limits<std::uint32_t>::max()) {
            return std::unexpected(SkinError::InvalidModel);
        }
        std::vector<std::byte> bytes(magic.begin(), magic.end());
        appendUInt32(bytes, static_cast<std::uint32_t>(geometry->size()));
        bytes.insert(bytes.end(), geometry->begin(), geometry->end());
        appendUInt32(bytes, static_cast<std::uint32_t>(model.palette.size()));
        for (const auto &joint : model.palette) {
            appendUInt32(bytes, joint.joint);
            for (const auto &column : joint.inverse_bind.columns) {
                for (const auto value : {column.x, column.y, column.z, column.w}) {
                    appendUInt32(bytes, std::bit_cast<std::uint32_t>(value));
                }
            }
        }
        for (const auto &part : model.influences) {
            const auto fields = std::as_bytes(std::span(part));
            bytes.insert(bytes.end(), fields.begin(), fields.end());
        }
        return bytes;
    } catch (const std::bad_alloc &) {
        return std::unexpected(SkinError::AllocationFailed);
    }
}

std::expected<SkinnedModelAsset, SkinError> readSkinnedModel(std::span<const std::byte> bytes) {
    if (bytes.size() < magic.size() || !std::ranges::equal(bytes.first(magic.size()), magic)) {
        return std::unexpected(SkinError::InvalidArchive);
    }
    bytes = bytes.subspan(magic.size());
    const auto size = takeUInt32(bytes);
    if (!size || *size > bytes.size()) {
        return std::unexpected(SkinError::InvalidArchive);
    }
    try {
        auto geometry = readModelAsset(bytes.first(*size));
        bytes = bytes.subspan(*size);
        const auto joint_count = takeUInt32(bytes);
        if (!geometry || !joint_count || *joint_count == 0 || *joint_count > 256) {
            return std::unexpected(SkinError::InvalidArchive);
        }
        SkinnedModelAsset result;
        result.geometry = std::move(*geometry);
        result.palette.resize(*joint_count);
        for (auto &joint : result.palette) {
            const auto index = takeUInt32(bytes);
            if (!index || *index > std::numeric_limits<std::uint16_t>::max()) {
                return std::unexpected(SkinError::InvalidArchive);
            }
            joint.joint = static_cast<std::uint16_t>(*index);
            for (auto &column : joint.inverse_bind.columns) {
                for (auto *value : {&column.x, &column.y, &column.z, &column.w}) {
                    const auto word = takeUInt32(bytes);
                    if (!word) {
                        return std::unexpected(SkinError::InvalidArchive);
                    }
                    *value = std::bit_cast<float>(*word);
                }
            }
        }
        static_assert(sizeof(SkinWeights) == 8);
        for (const auto &part : result.geometry.parts) {
            if (part.vertices.size() > bytes.size() / sizeof(SkinWeights)) {
                return std::unexpected(SkinError::InvalidArchive);
            }
            auto &influences = result.influences.emplace_back(part.vertices.size());
            auto fields = std::as_writable_bytes(std::span(influences));
            std::ranges::copy(bytes.first(fields.size()), fields.begin());
            bytes = bytes.subspan(fields.size());
        }
        if (!bytes.empty() || !validModel(result)) {
            return std::unexpected(SkinError::InvalidArchive);
        }
        return result;
    } catch (const std::bad_alloc &) {
        return std::unexpected(SkinError::AllocationFailed);
    }
}

std::expected<std::vector<StaticMeshVertex>, SkinError> skinVertices(const SkinnedModelAsset &model, std::size_t part,
                                                                     std::span<const math::Mat4> pose) {
    if (part >= model.geometry.parts.size() || part >= model.influences.size() || model.palette.empty() ||
        model.palette.size() > 256 || model.influences[part].size() != model.geometry.parts[part].vertices.size()) {
        return std::unexpected(SkinError::InvalidModel);
    }
    std::array<math::Mat4, 256> palette;
    for (std::size_t index = 0; index < model.palette.size(); ++index) {
        const auto &bind = model.palette[index];
        if (bind.joint >= pose.size() || !affine(pose[bind.joint]) || !affine(bind.inverse_bind)) {
            return std::unexpected(SkinError::InvalidPose);
        }
        std::ranges::transform(bind.inverse_bind.columns, palette[index].columns.begin(),
                               [&](auto column) { return pose[bind.joint].transform(column); });
    }
    try {
        auto result = model.geometry.parts[part].vertices;
        for (std::size_t index = 0; index < result.size(); ++index) {
            auto &vertex = result[index];
            const auto &weights = model.influences[part][index];
            if (!validWeights(weights, model.palette.size())) {
                return std::unexpected(SkinError::InvalidModel);
            }
            std::array<math::Vec3, 4> columns{};
            for (std::size_t influence = 0; influence < weights.weights.size(); ++influence) {
                const auto weight = static_cast<float>(weights.weights[influence]) / 255.0F;
                const auto &matrix = palette[weights.indices[influence]];
                for (std::size_t column = 0; column < columns.size(); ++column) {
                    columns[column] = columns[column] + xyz(matrix.columns[column]) * weight;
                }
            }
            const auto &[x, y, z, translation] = columns;
            vertex.position = x * vertex.position.x + y * vertex.position.y + z * vertex.position.z + translation;
            const auto normal_x = math::cross(y, z);
            const auto normal_y = math::cross(z, x);
            const auto normal_z = math::cross(x, y);
            const auto normal = normal_x * vertex.normal.x + normal_y * vertex.normal.y + normal_z * vertex.normal.z;
            vertex.normal = math::normalize(math::dot(x, normal_x) < 0.0F ? -normal : normal);
            if (!std::isfinite(vertex.position.x) || !std::isfinite(vertex.position.y) ||
                !std::isfinite(vertex.position.z) || !std::isfinite(vertex.normal.x) ||
                !std::isfinite(vertex.normal.y) || !std::isfinite(vertex.normal.z)) {
                return std::unexpected(SkinError::InvalidPose);
            }
        }
        return result;
    } catch (const std::bad_alloc &) {
        return std::unexpected(SkinError::AllocationFailed);
    }
}

} // namespace star
