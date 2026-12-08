#include "animation/animation_graph.hpp"

#include <algorithm>
#include <cmath>
#include <limits>
#include <utility>

namespace star {
namespace {

constexpr std::size_t max_states = 128;

bool validParameter(const AnimationParameter &value) {
    const auto *number = std::get_if<float>(&value);
    return number == nullptr || std::isfinite(*number);
}

bool validCondition(const AnimationCondition &condition, std::span<const AnimationParameter> parameters) {
    if (condition.parameter >= parameters.size() || !validParameter(condition.value) ||
        condition.value.index() != parameters[condition.parameter].index()) {
        return false;
    }
    if (const auto *trigger = std::get_if<AnimationTrigger>(&condition.value)) {
        return trigger->fired && condition.comparison == AnimationComparison::Equal;
    }
    switch (condition.comparison) {
    case AnimationComparison::Equal:
    case AnimationComparison::NotEqual:
        return true;
    case AnimationComparison::Less:
    case AnimationComparison::Greater:
        return std::holds_alternative<float>(condition.value) || std::holds_alternative<std::int64_t>(condition.value);
    }
    return false;
}

bool matches(const AnimationCondition &condition, const AnimationParameter &value) {
    switch (condition.comparison) {
    case AnimationComparison::Equal:
        return value == condition.value;
    case AnimationComparison::NotEqual:
        return value != condition.value;
    case AnimationComparison::Less:
        if (const auto *number = std::get_if<float>(&value)) {
            return *number < std::get<float>(condition.value);
        }
        return std::get<std::int64_t>(value) < std::get<std::int64_t>(condition.value);
    case AnimationComparison::Greater:
        if (const auto *number = std::get_if<float>(&value)) {
            return *number > std::get<float>(condition.value);
        }
        return std::get<std::int64_t>(value) > std::get<std::int64_t>(condition.value);
    }
    return false;
}

struct AxisSamples {
    std::size_t left;
    std::size_t right;
    float fraction;
};

std::expected<AxisSamples, AnimationGraphError> axisSamples(std::span<const float> axis, float coordinate) {
    if (axis.empty() || !std::isfinite(coordinate) ||
        !std::ranges::all_of(axis, [](float value) { return std::isfinite(value); }) ||
        std::ranges::adjacent_find(axis, std::greater_equal<float>{}) != axis.end()) {
        return std::unexpected(AnimationGraphError::InvalidBlendSpace);
    }
    const auto upper = std::ranges::upper_bound(axis, coordinate);
    if (upper == axis.begin()) {
        return AxisSamples{0, 0, 0.0F};
    }
    if (upper == axis.end()) {
        return AxisSamples{axis.size() - 1, axis.size() - 1, 0.0F};
    }
    const auto right = static_cast<std::size_t>(upper - axis.begin());
    const double left_value = axis[right - 1];
    const auto weight = static_cast<float>((coordinate - left_value) / (*upper - left_value));
    return AxisSamples{right - 1, right, weight};
}

void addWeight(BlendWeights &result, std::size_t index, float weight) {
    if (weight > 0.0F) {
        result.samples[result.count++] = {index, weight};
    }
}

} // namespace

AnimationGraphPlayer::AnimationGraphPlayer(AnimationGraph graph)
    : m_graph(std::move(graph)), m_samples(m_graph.states.size()), m_source_weights(m_samples.size(), 0.0F),
      m_target(m_graph.initial) {
    for (std::size_t index = 0; index < m_samples.size(); ++index) {
        m_samples[index].state = index;
    }
    m_samples[m_target].weight = 1.0F;
}

std::expected<AnimationGraphPlayer, AnimationGraphError> AnimationGraphPlayer::create(AnimationGraph graph) {
    if (graph.states.empty() || graph.states.size() > max_states || graph.initial >= graph.states.size() ||
        !std::ranges::all_of(graph.parameters, validParameter)) {
        return std::unexpected(AnimationGraphError::InvalidGraph);
    }
    for (std::size_t index = 0; index < graph.states.size(); ++index) {
        const auto &state = graph.states[index];
        const auto end = graph.states.begin() + static_cast<std::ptrdiff_t>(index);
        if (state.empty() || std::find(graph.states.begin(), end, state) != end) {
            return std::unexpected(AnimationGraphError::InvalidGraph);
        }
    }
    for (const auto &edge : graph.transitions) {
        if (edge.from >= graph.states.size() || edge.to >= graph.states.size() || edge.from == edge.to ||
            !std::isfinite(edge.duration) || edge.duration < 0.0F ||
            !std::ranges::all_of(
                edge.conditions, [&](const auto &condition) { return validCondition(condition, graph.parameters); })) {
            return std::unexpected(AnimationGraphError::InvalidGraph);
        }
    }
    return AnimationGraphPlayer(std::move(graph));
}

std::expected<void, AnimationGraphError> AnimationGraphPlayer::setParameter(std::size_t index,
                                                                            AnimationParameter value) {
    if (index >= m_graph.parameters.size() || value.index() != m_graph.parameters[index].index() ||
        !validParameter(value)) {
        return std::unexpected(AnimationGraphError::InvalidParameter);
    }
    m_graph.parameters[index] = value;
    return {};
}

std::expected<std::span<const AnimationStateSample>, AnimationGraphError> AnimationGraphPlayer::advance(float delta) {
    if (!std::isfinite(delta) || delta < 0.0F) {
        return std::unexpected(AnimationGraphError::InvalidTime);
    }
    if (m_elapsed >= m_duration || m_interruptible) {
        const auto edge = std::ranges::find_if(m_graph.transitions, [&](const auto &transition) {
            return transition.from == m_target &&
                   std::ranges::all_of(transition.conditions, [&](const auto &condition) {
                       return matches(condition, m_graph.parameters[condition.parameter]);
                   });
        });
        if (edge != m_graph.transitions.end()) {
            std::ranges::transform(m_samples, m_source_weights.begin(), &AnimationStateSample::weight);
            m_target = edge->to;
            if (m_samples[m_target].weight == 0.0F) {
                m_samples[m_target].time = 0.0;
            }
            m_elapsed = 0.0;
            m_duration = edge->duration;
            m_interruptible = edge->interruptible;
            for (const auto &condition : edge->conditions) {
                if (auto *trigger = std::get_if<AnimationTrigger>(&m_graph.parameters[condition.parameter])) {
                    trigger->fired = false;
                }
            }
        }
    }
    m_elapsed = std::min(static_cast<double>(m_duration), m_elapsed + delta);
    const auto progress = m_duration == 0.0F ? 1.0F : static_cast<float>(m_elapsed / m_duration);
    for (auto &sample : m_samples) {
        const auto index = sample.state;
        sample.previous_time = sample.time;
        if (sample.weight > 0.0F || index == m_target) {
            sample.time += delta;
        }
        sample.weight = m_source_weights[index] * (1.0F - progress);
        if (index == m_target) {
            sample.weight += progress;
        }
    }
    return std::span<const AnimationStateSample>(m_samples);
}

std::expected<BlendWeights, AnimationGraphError> evaluateBlendSpace(std::span<const float> thresholds,
                                                                    float coordinate) {
    const auto axis = axisSamples(thresholds, coordinate);
    if (!axis) {
        return std::unexpected(axis.error());
    }
    BlendWeights result;
    addWeight(result, axis->left, 1.0F - axis->fraction);
    addWeight(result, axis->right, axis->fraction);
    return result;
}

std::expected<BlendWeights, AnimationGraphError> evaluateBlendSpace(std::span<const float> x, std::span<const float> y,
                                                                    math::Vec2 coordinate) {
    const auto column = axisSamples(x, coordinate.x);
    const auto row = axisSamples(y, coordinate.y);
    if (!column || !row || y.size() > std::numeric_limits<std::size_t>::max() / x.size()) {
        return std::unexpected(AnimationGraphError::InvalidBlendSpace);
    }
    const auto top = row->left * x.size();
    const auto bottom = row->right * x.size();
    BlendWeights result;
    addWeight(result, top + column->left, (1.0F - row->fraction) * (1.0F - column->fraction));
    addWeight(result, top + column->right, (1.0F - row->fraction) * column->fraction);
    addWeight(result, bottom + column->left, row->fraction * (1.0F - column->fraction));
    addWeight(result, bottom + column->right, row->fraction * column->fraction);
    return result;
}

std::expected<std::vector<std::size_t>, AnimationGraphError>
collectAnimationEvents(std::span<const AnimationEvent> events, double duration, double previous, double current,
                       bool loop) {
    if (!std::isfinite(duration) || duration <= 0.0 || !std::isfinite(previous) || !std::isfinite(current) ||
        current < 0.0 || previous > current) {
        return std::unexpected(AnimationGraphError::InvalidTime);
    }
    double last = 0.0;
    for (const auto &event : events) {
        if (!std::isfinite(event.time) || event.time < last || event.time >= duration || event.name.empty()) {
            return std::unexpected(AnimationGraphError::InvalidGraph);
        }
        last = event.time;
    }
    std::vector<std::size_t> result;
    if (events.empty()) {
        return result;
    }
    auto first = previous;
    auto end = current;
    double cycles = 0.0;
    if (loop) {
        const double start_cycle = std::floor(std::max(0.0, previous) / duration);
        cycles = std::floor(current / duration) - start_cycle;
        first = previous < 0.0 ? previous : std::fmod(previous, duration);
        end = std::fmod(current, duration);
    }
    constexpr std::size_t event_limit = 4096;
    if (!std::isfinite(cycles) || cycles > static_cast<double>(event_limit)) {
        return std::unexpected(AnimationGraphError::EventLimit);
    }
    const auto cycle_count = static_cast<std::size_t>(cycles);
    for (std::size_t cycle = 0; cycle <= cycle_count; ++cycle) {
        for (std::size_t index = 0; index < events.size(); ++index) {
            const auto time = events[index].time;
            if ((cycle != 0 || time > first) && (cycle != cycle_count || time <= end)) {
                if (result.size() == event_limit) {
                    return std::unexpected(AnimationGraphError::EventLimit);
                }
                result.push_back(index);
            }
        }
    }
    return result;
}

} // namespace star
