#pragma once

#include "asset-pipeline/skinned_model_importer.hpp"

#include <algorithm>
#include <cmath>
#include <utility>

namespace star::asset_pipeline {

using SourceInfluence = std::pair<std::uint8_t, double>;

inline std::optional<SkinWeights> packSkinWeights(std::span<SourceInfluence> influences) {
    if (!std::ranges::all_of(influences,
                             [](const auto &entry) { return std::isfinite(entry.second) && entry.second >= 0.0; })) {
        return {};
    }
    std::ranges::sort(influences, {}, &SourceInfluence::first);
    std::size_t unique = 0;
    for (const auto source : influences) {
        if (unique > 0 && influences[unique - 1].first == source.first) {
            influences[unique - 1].second += source.second;
        } else {
            influences[unique++] = source;
        }
    }
    auto combined = influences.first(unique);
    std::ranges::sort(combined, [](const auto &left, const auto &right) {
        return left.second == right.second ? left.first < right.first : left.second > right.second;
    });
    const auto count = std::min(combined.size(), std::size_t{4});
    double sum = 0.0;
    for (const auto &[joint, weight] : influences.first(count)) {
        sum += weight;
    }
    if (!(sum > 0.0) || !std::isfinite(sum)) {
        return {};
    }
    SkinWeights result;
    unsigned remaining = 255;
    for (std::size_t index = 0; index < count; ++index) {
        const auto [joint, weight] = influences[index];
        const auto fraction = static_cast<unsigned>(std::floor(weight / sum * 255.0));
        result.indices[index] = joint;
        result.weights[index] = static_cast<std::uint8_t>(std::min(remaining, fraction));
        remaining -= result.weights[index];
    }
    result.weights.front() = static_cast<std::uint8_t>(result.weights.front() + remaining);
    return result;
}

inline std::expected<ImportedSkinnedModel, ModelImportError>
finishSkin(SkinnedModelAsset model, std::span<const SourceJoint> joints, std::span<const SourceAnimation> clips) {
    auto animation = cookSkeletalAnimation(joints, clips);
    if (!animation) {
        return std::unexpected(ModelImportError{"Cannot cook skeletal animation"});
    }
    std::vector<std::string> names;
    names.reserve(clips.size());
    for (const auto &clip : clips) {
        names.push_back(clip.name);
    }
    for (auto &joint : model.palette) {
        joint.joint = animation->joint_remap[joint.joint];
    }
    return ImportedSkinnedModel{std::move(model), std::move(*animation), std::move(names)};
}

} // namespace star::asset_pipeline
