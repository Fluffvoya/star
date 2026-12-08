#pragma once

#include "animation/export.hpp"
#include "core/guid.hpp"
#include "serialization/archive.hpp"

#include <chrono>
#include <cstddef>
#include <expected>
#include <string>
#include <vector>

namespace star {

enum class SpriteLoopMode { Once, Loop };

struct SpriteAnimationFrame {
    std::string region;
    std::chrono::milliseconds duration{};
    std::string event;
    friend bool operator==(const SpriteAnimationFrame &, const SpriteAnimationFrame &) = default;
};

struct SpriteAnimation {
    static constexpr std::size_t max_frames = 4096;
    Guid atlas;
    SpriteLoopMode loop_mode = SpriteLoopMode::Loop;
    std::vector<SpriteAnimationFrame> frames;
    friend bool operator==(const SpriteAnimation &, const SpriteAnimation &) = default;
};

[[nodiscard]] STAR_ANIMATION_API std::expected<SpriteAnimation, serialization::ArchiveError>
readSpriteAnimation(const serialization::ArchiveDocument &document);

[[nodiscard]] STAR_ANIMATION_API std::expected<serialization::ArchiveDocument, serialization::ArchiveError>
writeSpriteAnimation(const SpriteAnimation &animation);

enum class SpriteAnimationError { InvalidClip, InvalidDelta, EventLimit, AllocationFailed };

struct SpriteAnimationStep {
    // Indices into the clip's frames, in entry order, including the initial frame on the first advance.
    std::vector<std::size_t> events;
};

struct STAR_ANIMATION_API SpriteAnimator {
    static constexpr std::size_t max_events_per_step = 4096;

    [[nodiscard]] static std::expected<SpriteAnimator, SpriteAnimationError> create(SpriteAnimation clip);
    [[nodiscard]] std::expected<SpriteAnimationStep, SpriteAnimationError> advance(std::chrono::microseconds delta);
    void restart() noexcept;

    [[nodiscard]] const SpriteAnimation &clip() const noexcept { return m_clip; }
    [[nodiscard]] const SpriteAnimationFrame &frame() const noexcept { return m_clip.frames[m_frame]; }
    [[nodiscard]] std::size_t frameIndex() const noexcept { return m_frame; }
    [[nodiscard]] bool finished() const noexcept { return m_finished; }

  private:
    explicit SpriteAnimator(SpriteAnimation clip);
    SpriteAnimation m_clip;
    std::chrono::microseconds m_cycle{};
    std::chrono::microseconds m_elapsed{};
    std::size_t m_frame = 0;
    bool m_has_events = false;
    bool m_entered = false;
    bool m_finished = false;
};

} // namespace star
