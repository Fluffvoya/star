#include "animation/sprite_animation.hpp"

#include <algorithm>
#include <charconv>
#include <cstdint>
#include <limits>
#include <new>
#include <string_view>
#include <utility>

namespace star {
namespace {

using namespace serialization;
using namespace std::chrono;
using Mapping = ArchiveValue::Mapping;
using Sequence = ArchiveValue::Sequence;

constexpr auto max_duration = milliseconds(std::numeric_limits<std::uint32_t>::max());

bool validClip(const SpriteAnimation &animation) {
    return animation.atlas.isValid() &&
           (animation.loop_mode == SpriteLoopMode::Once || animation.loop_mode == SpriteLoopMode::Loop) &&
           !animation.frames.empty() && animation.frames.size() <= SpriteAnimation::max_frames &&
           std::ranges::all_of(animation.frames, [](const SpriteAnimationFrame &frame) {
               return !frame.region.empty() && frame.duration > milliseconds::zero() && frame.duration <= max_duration;
           });
}

auto invalid(std::string path) {
    return std::unexpected(ArchiveError{ArchiveErrorCode::InvalidInput, std::move(path)});
}

std::string_view scalar(const Mapping &mapping, std::string_view key) {
    const auto item = mapping.find(key);
    if (item != mapping.end()) {
        if (const auto *plain = std::get_if<PlainScalar>(&item->second.value)) {
            return plain->text;
        }
        if (const auto *quoted = std::get_if<std::string>(&item->second.value)) {
            return *quoted;
        }
    }
    return {};
}

} // namespace

std::expected<SpriteAnimation, ArchiveError> readSpriteAnimation(const ArchiveDocument &document) {
    if (document.type_name != "SpriteAnimation") {
        return std::unexpected(ArchiveError{ArchiveErrorCode::TypeMismatch, "/Type"});
    }
    if (document.version != 1) {
        return std::unexpected(ArchiveError{ArchiveErrorCode::UnsupportedVersion, "/Version"});
    }
    const auto atlas = Guid::parse(scalar(document.fields, "Atlas"));
    if (!atlas || !atlas->isValid()) {
        return invalid("/Atlas");
    }
    const auto loop = scalar(document.fields, "Loop");
    if (loop != "Once" && loop != "Loop") {
        return invalid("/Loop");
    }
    const auto frames_field = document.fields.find("Frames");
    const auto *frames =
        frames_field == document.fields.end() ? nullptr : std::get_if<Sequence>(&frames_field->second.value);
    if (frames == nullptr || frames->empty() || frames->size() > SpriteAnimation::max_frames) {
        return invalid("/Frames");
    }
    SpriteAnimation result{*atlas, loop == "Once" ? SpriteLoopMode::Once : SpriteLoopMode::Loop, {}};
    result.frames.reserve(frames->size());
    for (const auto &frame : *frames) {
        const auto *fields = std::get_if<Mapping>(&frame.value);
        if (fields == nullptr || scalar(*fields, "Region").empty()) {
            return invalid("/Frames/Region");
        }
        const auto text = scalar(*fields, "DurationMs");
        if (text.empty()) {
            return invalid("/Frames/DurationMs");
        }
        std::uint32_t count = 0;
        const auto end = text.data() + text.size();
        const auto parsed = std::from_chars(text.data(), end, count);
        if (parsed.ec != std::errc{} || parsed.ptr != end || count == 0) {
            return invalid("/Frames/DurationMs");
        }
        const auto event = scalar(*fields, "Event");
        const auto event_field = fields->find("Event");
        if (event_field != fields->end() && !std::holds_alternative<std::string>(event_field->second.value) &&
            !std::holds_alternative<PlainScalar>(event_field->second.value)) {
            return invalid("/Frames/Event");
        }
        result.frames.push_back({std::string(scalar(*fields, "Region")), milliseconds(count), std::string(event)});
    }
    return result;
}

std::expected<ArchiveDocument, ArchiveError> writeSpriteAnimation(const SpriteAnimation &animation) {
    if (!validClip(animation)) {
        return invalid("/SpriteAnimation");
    }
    Sequence frames;
    frames.reserve(animation.frames.size());
    for (const auto &frame : animation.frames) {
        Mapping fields{{"Region", {frame.region}},
                       {"DurationMs", {PlainScalar{std::to_string(frame.duration.count())}}}};
        if (!frame.event.empty()) {
            fields.emplace("Event", ArchiveValue{frame.event});
        }
        frames.push_back({std::move(fields)});
    }
    const std::string loop = animation.loop_mode == SpriteLoopMode::Once ? "Once" : "Loop";
    return ArchiveDocument{
        "SpriteAnimation",
        1,
        {{"Atlas", {animation.atlas.toString()}}, {"Loop", {loop}}, {"Frames", {std::move(frames)}}}};
}

SpriteAnimator::SpriteAnimator(SpriteAnimation clip) : m_clip(std::move(clip)) {
    for (const auto &frame : m_clip.frames) {
        m_cycle += frame.duration;
        m_has_events |= !frame.event.empty();
    }
}

std::expected<SpriteAnimator, SpriteAnimationError> SpriteAnimator::create(SpriteAnimation clip) {
    if (!validClip(clip)) {
        return std::unexpected(SpriteAnimationError::InvalidClip);
    }
    return SpriteAnimator(std::move(clip));
}

std::expected<SpriteAnimationStep, SpriteAnimationError> SpriteAnimator::advance(microseconds delta) {
    if (delta < microseconds::zero()) {
        return std::unexpected(SpriteAnimationError::InvalidDelta);
    }
    SpriteAnimationStep result;
    if (m_finished) {
        return result;
    }

    std::size_t index = m_frame;
    auto elapsed = m_elapsed;
    bool finished = false;
    if (m_clip.loop_mode == SpriteLoopMode::Loop) {
        if (!m_has_events) {
            delta %= m_cycle;
        } else if (delta / m_cycle > static_cast<microseconds::rep>(max_events_per_step)) {
            return std::unexpected(SpriteAnimationError::EventLimit);
        }
    }

    try {
        if (!m_entered && !frame().event.empty()) {
            result.events.push_back(index);
        }
        auto remaining = duration_cast<microseconds>(m_clip.frames[index].duration) - elapsed;
        while (delta >= remaining) {
            delta -= remaining;
            if (index + 1 == m_clip.frames.size() && m_clip.loop_mode == SpriteLoopMode::Once) {
                finished = true;
                break;
            }
            index = (index + 1) % m_clip.frames.size();
            elapsed = microseconds::zero();
            remaining = duration_cast<microseconds>(m_clip.frames[index].duration);
            if (!m_clip.frames[index].event.empty()) {
                if (result.events.size() == max_events_per_step) {
                    return std::unexpected(SpriteAnimationError::EventLimit);
                }
                result.events.push_back(index);
            }
        }
    } catch (const std::bad_alloc &) {
        return std::unexpected(SpriteAnimationError::AllocationFailed);
    }
    m_frame = index;
    m_elapsed = finished ? duration_cast<microseconds>(m_clip.frames[index].duration) : elapsed + delta;
    m_entered = true;
    m_finished = finished;
    return result;
}

void SpriteAnimator::restart() noexcept {
    m_frame = 0;
    m_elapsed = microseconds::zero();
    m_entered = false;
    m_finished = false;
}

} // namespace star
