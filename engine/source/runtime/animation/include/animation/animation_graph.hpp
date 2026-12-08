#pragma once

#include "animation/export.hpp"
#include "core/math.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <span>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

namespace star {

struct AnimationTrigger {
    bool fired = false;
    friend bool operator==(AnimationTrigger, AnimationTrigger) = default;
};
using AnimationParameter = std::variant<float, std::int64_t, bool, AnimationTrigger>;

enum class AnimationComparison { Equal, NotEqual, Less, Greater };

struct AnimationCondition {
    std::size_t parameter = 0;
    AnimationComparison comparison = AnimationComparison::Equal;
    AnimationParameter value;
};

struct AnimationTransition {
    std::size_t from = 0;
    std::size_t to = 0;
    float duration = 0.0F;
    bool interruptible = false;
    std::vector<AnimationCondition> conditions;
};

struct AnimationGraph {
    std::vector<std::string> states;
    std::size_t initial = 0;
    std::vector<AnimationParameter> parameters;
    std::vector<AnimationTransition> transitions;
};

enum class AnimationGraphError { InvalidGraph, InvalidParameter, InvalidTime, InvalidBlendSpace, EventLimit };

struct AnimationStateSample {
    std::size_t state = 0;
    double previous_time = 0.0;
    double time = 0.0;
    float weight = 0.0F;
};

class STAR_ANIMATION_API AnimationGraphPlayer {
  public:
    [[nodiscard]] static std::expected<AnimationGraphPlayer, AnimationGraphError> create(AnimationGraph graph);
    [[nodiscard]] std::expected<void, AnimationGraphError> setParameter(std::size_t index, AnimationParameter value);
    [[nodiscard]] std::span<const AnimationParameter> parameters() const noexcept { return m_graph.parameters; }
    // At most one transition is taken per call, in authored order. A fired trigger is
    // consumed by the transition that uses it. Pose weights include interrupted source states.
    [[nodiscard]] std::expected<std::span<const AnimationStateSample>, AnimationGraphError> advance(float delta);
    [[nodiscard]] std::size_t state() const noexcept { return m_target; }

  private:
    explicit AnimationGraphPlayer(AnimationGraph graph);

    AnimationGraph m_graph;
    std::vector<AnimationStateSample> m_samples;
    std::vector<float> m_source_weights;
    std::size_t m_target = 0;
    double m_elapsed = 0.0;
    float m_duration = 0.0F;
    bool m_interruptible = true;
};

struct BlendSample {
    std::size_t index = 0;
    float weight = 0.0F;
};

struct BlendWeights {
    std::array<BlendSample, 4> samples{};
    std::size_t count = 0;

    [[nodiscard]] std::span<const BlendSample> active() const noexcept { return {samples.data(), count}; }
};

// Thresholds are strictly increasing. The 2D grid uses row-major order, with x varying fastest.
// Coordinates outside the grid clamp to its edges.
[[nodiscard]] STAR_ANIMATION_API std::expected<BlendWeights, AnimationGraphError>
evaluateBlendSpace(std::span<const float> thresholds, float coordinate);
[[nodiscard]] STAR_ANIMATION_API std::expected<BlendWeights, AnimationGraphError>
evaluateBlendSpace(std::span<const float> x, std::span<const float> y, math::Vec2 coordinate);

struct AnimationEvent {
    double time = 0.0;
    std::string name;
};

// Returns indices for events in (previous, current]. Pass a negative previous time on initial entry.
// Event times are sorted in authoring order and must be strictly below the clip duration.
[[nodiscard]] STAR_ANIMATION_API std::expected<std::vector<std::size_t>, AnimationGraphError>
collectAnimationEvents(std::span<const AnimationEvent> events, double duration, double previous, double current,
                       bool loop);

} // namespace star
