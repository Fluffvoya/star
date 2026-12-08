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

std::string_view scalar(const ArchiveValue &item) {
    if (const auto *value = std::get_if<std::string>(&item.value)) {
        return *value;
    }
    if (const auto *value = std::get_if<PlainScalar>(&item.value)) {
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

bool isNumeric(std::size_t index, std::span<const AnimationParameter> parameters) {
    return index < parameters.size() && (std::holds_alternative<float>(parameters[index]) ||
                                         std::holds_alternative<std::int64_t>(parameters[index]));
}

std::optional<std::vector<float>> readFloats(const Mapping &data, std::string_view key, std::size_t limit) {
    const auto *values = field<Sequence>(data, key);
    if (!values || values->size() > limit) {
        return {};
    }
    std::vector<float> result;
    result.reserve(values->size());
    for (const auto &item : *values) {
        const auto value = number<float>(scalar(item));
        if (!value) {
            return {};
        }
        result.push_back(*value);
    }
    return result;
}

std::expected<AnimationBlendSpaceAsset, ArchiveError> readBlendSpace(const Mapping &data,
                                                                     std::span<const AnimationParameter> parameters) {
    const auto x_parameter = number<std::size_t>(text(data, "XParameter"));
    auto x = readFloats(data, "X", 32);
    std::optional<std::size_t> y_parameter;
    std::vector<float> y;
    if (data.contains("YParameter") || data.contains("Y")) {
        y_parameter = number<std::size_t>(text(data, "YParameter"));
        auto values = readFloats(data, "Y", 32);
        if (!y_parameter || !isNumeric(*y_parameter, parameters) || !values || values->empty() ||
            !evaluateBlendSpace(*values, 0.0F)) {
            return invalid("/States/BlendSpace/Y");
        }
        y = std::move(*values);
    }
    if (!x_parameter || !isNumeric(*x_parameter, parameters) || !x || !evaluateBlendSpace(*x, 0.0F)) {
        return invalid("/States/BlendSpace/X");
    }
    const auto count = x->size() * std::max(std::size_t{1}, y.size());
    const auto *clips = field<Sequence>(data, "Clips");
    if (!clips || clips->size() != count || count > 32) {
        return invalid("/States/BlendSpace/Clips");
    }
    AnimationBlendSpaceAsset result{*x_parameter, y_parameter, std::move(*x), std::move(y), {}};
    result.clips.reserve(count);
    for (const auto &item : *clips) {
        const auto clip = Guid::parse(scalar(item));
        if (!clip || !clip->isValid()) {
            return invalid("/States/BlendSpace/Clips");
        }
        result.clips.push_back(*clip);
    }
    return result;
}

std::expected<std::vector<AnimationLayerAsset>, ArchiveError>
readLayers(const Sequence &layers, std::span<const AnimationParameter> parameters) {
    if (layers.size() > 16) {
        return invalid("/States/Layers");
    }
    std::vector<AnimationLayerAsset> result;
    for (const auto &item : layers) {
        const auto *data = std::get_if<Mapping>(&item.value);
        if (!data) {
            return invalid("/States/Layers");
        }
        const auto clip = Guid::parse(text(*data, "Clip"));
        const auto weight = number<float>(text(*data, "Weight"));
        if (!clip || !clip->isValid() || !weight || *weight < 0.0F || *weight > 1.0F) {
            return invalid("/States/Layers");
        }
        AnimationLayerAsset layer{*clip, *weight, {}, {}};
        if (data->contains("Parameter")) {
            layer.parameter = number<std::size_t>(text(*data, "Parameter"));
            if (!layer.parameter || !isNumeric(*layer.parameter, parameters)) {
                return invalid("/States/Layers/Parameter");
            }
        }
        if (data->contains("Mask")) {
            auto mask = readFloats(*data, "Mask", 1024);
            if (!mask || !std::ranges::all_of(*mask, [](float value) { return value >= 0.0F && value <= 1.0F; })) {
                return invalid("/States/Layers/Mask");
            }
            layer.mask = std::move(*mask);
        }
        result.push_back(std::move(layer));
    }
    return result;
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
        auto &target = result.states.emplace_back(AnimationStateAsset{*clip, *loop, {}, {}, {}});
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

    // Interrupted transitions can retain source states. Bound their combined sampling cost at load time.
    std::size_t pose_layers = 0;
    for (std::size_t index = 0; index < states->size(); ++index) {
        const auto &source = std::get<Mapping>((*states)[index].value);
        auto &target = result.states[index];
        if (source.contains("BlendSpace")) {
            const auto *blend = field<Mapping>(source, "BlendSpace");
            if (!blend) {
                return invalid("/States/BlendSpace");
            }
            auto parsed = readBlendSpace(*blend, result.graph.parameters);
            if (!parsed) {
                return std::unexpected(parsed.error());
            }
            pose_layers += std::min(std::size_t{2}, parsed->x.size()) *
                           std::clamp(parsed->y.size(), std::size_t{1}, std::size_t{2});
            target.blend_space = std::move(*parsed);
        } else {
            ++pose_layers;
        }
        if (source.contains("Layers")) {
            const auto *layers = field<Sequence>(source, "Layers");
            if (!layers) {
                return invalid("/States/Layers");
            }
            auto parsed = readLayers(*layers, result.graph.parameters);
            if (!parsed) {
                return std::unexpected(parsed.error());
            }
            pose_layers += parsed->size();
            target.layers = std::move(*parsed);
        }
    }
    if (pose_layers > 32) {
        return invalid("/States");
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
