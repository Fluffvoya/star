#pragma once

#include "animation/animation_graph.hpp"
#include "core/guid.hpp"
#include "serialization/archive.hpp"

#include <optional>

namespace star {

struct AnimationBlendSpaceAsset {
    std::size_t x_parameter;
    std::optional<std::size_t> y_parameter;
    std::vector<float> x;
    std::vector<float> y;
    std::vector<Guid> clips;
};

struct AnimationLayerAsset {
    Guid clip;
    float weight;
    std::optional<std::size_t> parameter;
    std::vector<float> mask;
};

struct AnimationStateAsset {
    Guid clip;
    bool loop = true;
    std::vector<AnimationEvent> events;
    std::optional<AnimationBlendSpaceAsset> blend_space;
    std::vector<AnimationLayerAsset> layers;
};

struct AnimationGraphAsset {
    AnimationGraph graph;
    std::vector<AnimationStateAsset> states;
    std::optional<std::uint16_t> root_motion_joint;
};

// Parameter slots and state slots are indexed in declaration order.
[[nodiscard]] STAR_ANIMATION_API std::expected<AnimationGraphAsset, serialization::ArchiveError>
readAnimationGraph(const serialization::ArchiveDocument &document);

} // namespace star
