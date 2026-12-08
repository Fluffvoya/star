#pragma once

#include "animation/animation_graph.hpp"
#include "core/guid.hpp"
#include "serialization/archive.hpp"

#include <optional>

namespace star {

struct AnimationStateAsset {
    Guid clip;
    bool loop = true;
    std::vector<AnimationEvent> events;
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
