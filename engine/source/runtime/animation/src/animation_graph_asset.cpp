#include "animation/animation_graph_asset.hpp"

#include <algorithm>
#include <charconv>
#include <cmath>
#include <limits>
#include <utility>

namespace star {
namespace {

using namespace serialization;
using Mapping = ArchiveValue::Mapping;
using Sequence = ArchiveValue::Sequence;

auto invalid(std::string path) {
    return std::unexpected(ArchiveError{ArchiveErrorCode::InvalidInput, std::move(path)});
}

template <typename T> const T *field(const Mapping &mapping, std::string_view key) {
    const auto found = mapping.find(key);
    return found == mapping.end() ? nullptr : std::get_if<T>(&found->second.value);
}

std::string_view text(const Mapping &mapping, std::string_view key) {
    if (const auto *value = field<std::string>(mapping, key)) {
        return *value;
    }
    if (const auto *value = field<PlainScalar>(mapping, key)) {
        return value->text;
    }
    return {};
}

template <typename T> std::optional<T> number(std::string_view text) {
    if (text.empty()) {
        return {};
    }
    T value{};
    const auto end = text.data() + text.size();
    const auto parsed = std::from_chars(text.data(), end, value);
    if (parsed.ec != std::errc{} || parsed.ptr != end) {
        return {};
    }
    if constexpr (std::is_floating_point_v<T>) {
        if (!std::isfinite(value)) {
            return {};
        }
    }
    return value;
}

std::optional<bool> boolean(std::string_view value) {
    if (value == "true") {
        return true;
    }
    if (value == "false") {
        return false;
    }
    return {};
}

std::optional<AnimationParameter> parameter(std::string_view type, std::string_view value) {
    if (type == "Float") {
        return number<float>(value).transform([](auto parsed) { return AnimationParameter(parsed); });
    }
    if (type == "Int") {
        return number<std::int64_t>(value).transform([](auto parsed) { return AnimationParameter(parsed); });
    }
    if (type == "Bool") {
        return boolean(value).transform([](auto parsed) { return AnimationParameter(parsed); });
    }
    if (type == "Trigger") {
        return boolean(value).transform([](auto parsed) { return AnimationParameter(AnimationTrigger{parsed}); });
    }
    return {};
}

std::optional<AnimationComparison> comparison(std::string_view op) {
    if (op == "Equal") {
        return AnimationComparison::Equal;
    }
    if (op == "NotEqual") {
        return AnimationComparison::NotEqual;
    }
    if (op == "Less") {
        return AnimationComparison::Less;
    }
    if (op == "Greater") {
        return AnimationComparison::Greater;
    }
    return {};
}

} // namespace

std::expected<AnimationGraphAsset, ArchiveError> readAnimationGraph(const ArchiveDocument &document) {
    if (document.type_name != "AnimationGraph") {
        return std::unexpected(ArchiveError{ArchiveErrorCode::TypeMismatch, "/Type"});
    }
    if (document.version != 1) {
        return std::unexpected(ArchiveError{ArchiveErrorCode::UnsupportedVersion, "/Version"});
    }
    AnimationGraphAsset result;
    const auto &properties = document.fields;
    const auto *states = field<Sequence>(properties, "States");
    const auto initial = number<std::size_t>(text(properties, "Initial"));
    if (!initial || !states || states->empty() || states->size() > 32 || *initial >= states->size()) {
        return invalid("/States");
    }
    result.graph.initial = *initial;
    if (properties.contains("RootMotionJoint")) {
        result.root_motion_joint = number<std::uint16_t>(text(properties, "RootMotionJoint"));
        if (!result.root_motion_joint) {
            return invalid("/RootMotionJoint");
        }
    }
    for (const auto &value : *states) {
        const auto *state = std::get_if<Mapping>(&value.value);
        if (!state) {
            return invalid("/States");
        }
        const auto guid_text = text(*state, "Clip");
        const auto clip = Guid::parse(guid_text);
        const auto name = text(*state, "Name");
        const auto loop = state->contains("Loop") ? boolean(text(*state, "Loop")) : std::optional(true);
        if (!clip || !clip->isValid() || name.empty() || !loop) {
            return invalid("/States");
        }
        result.graph.states.emplace_back(name);
        auto &target = result.states.emplace_back(AnimationStateAsset{*clip, *loop, {}});
        if (state->contains("Events")) {
            const auto *events = field<Sequence>(*state, "Events");
            if (!events || events->size() > 4096) {
                return invalid("/States/Events");
            }
            double previous = 0.0;
            for (const auto &item : *events) {
                const auto *event = std::get_if<Mapping>(&item.value);
                const auto time = event ? number<double>(text(*event, "Time")) : std::nullopt;
                if (!time || *time < previous || text(*event, "Name").empty()) {
                    return invalid("/States/Events");
                }
                target.events.push_back({*time, std::string(text(*event, "Name"))});
                previous = *time;
            }
        }
    }

    std::vector<std::string> types;
    if (properties.contains("Parameters")) {
        const auto *parameters = field<Sequence>(properties, "Parameters");
        if (!parameters || parameters->size() > 128) {
            return invalid("/Parameters");
        }
        for (const auto &entry : *parameters) {
            const auto *map = std::get_if<Mapping>(&entry.value);
            const auto value = map ? parameter(text(*map, "Type"), text(*map, "Default")) : std::nullopt;
            if (!value) {
                return invalid("/Parameters");
            }
            types.emplace_back(text(*map, "Type"));
            result.graph.parameters.push_back(*value);
        }
    }

    if (properties.contains("Transitions")) {
        const auto *edges = field<Sequence>(properties, "Transitions");
        if (!edges || edges->size() > 4096) {
            return invalid("/Transitions");
        }
        for (const auto &entry : *edges) {
            const auto *edge = std::get_if<Mapping>(&entry.value);
            if (!edge) {
                return invalid("/Transitions");
            }
            const auto from = number<std::size_t>(text(*edge, "From"));
            const auto to = number<std::size_t>(text(*edge, "To"));
            const auto duration = number<float>(text(*edge, "Duration"));
            const auto interrupt =
                edge->contains("Interruptible") ? boolean(text(*edge, "Interruptible")) : std::optional(false);
            if (!from || !to || !duration || !interrupt) {
                return invalid("/Transitions");
            }
            auto &transition =
                result.graph.transitions.emplace_back(AnimationTransition{*from, *to, *duration, *interrupt, {}});
            if (edge->contains("Conditions")) {
                const auto *conditions = field<Sequence>(*edge, "Conditions");
                if (!conditions || conditions->size() > 128) {
                    return invalid("/Transitions/Conditions");
                }
                for (const auto &condition : *conditions) {
                    const auto *map = std::get_if<Mapping>(&condition.value);
                    const auto slot = map ? number<std::size_t>(text(*map, "Parameter")) : std::nullopt;
                    if (!slot || *slot >= types.size()) {
                        return invalid("/Transitions/Conditions/Parameter");
                    }
                    const auto operation = comparison(text(*map, "Comparison"));
                    const auto value = parameter(types[*slot], text(*map, "Value"));
                    if (!operation || !value) {
                        return invalid("/Transitions/Conditions");
                    }
                    transition.conditions.push_back({*slot, *operation, *value});
                }
            }
        }
    }
    if (!AnimationGraphPlayer::create(result.graph)) {
        return invalid("/AnimationGraph");
    }
    return result;
}

} // namespace star
