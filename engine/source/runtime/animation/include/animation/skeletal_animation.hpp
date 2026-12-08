#pragma once

#include "animation/export.hpp"
#include "core/math.hpp"

#include <cstddef>
#include <cstdint>
#include <expected>
#include <memory>
#include <span>
#include <string_view>

namespace star {

enum class SkeletalError { InvalidArchive, InvalidInput, IncompatibleSkeleton, SamplingFailed, AllocationFailed };

class STAR_ANIMATION_API Skeleton {
  public:
    // Accepts cooked asset bytes from the Star asset pipeline.
    [[nodiscard]] static std::expected<Skeleton, SkeletalError> load(std::span<const std::byte> bytes);
    [[nodiscard]] std::size_t jointCount() const noexcept;
    [[nodiscard]] std::string_view jointName(std::size_t joint) const noexcept;
    [[nodiscard]] std::int16_t jointParent(std::size_t joint) const noexcept;

  private:
    friend class SkeletalPlayer;
    struct Data;
    explicit Skeleton(std::shared_ptr<const Data> data);
    std::shared_ptr<const Data> m_data;
};

class STAR_ANIMATION_API AnimationClip {
  public:
    [[nodiscard]] static std::expected<AnimationClip, SkeletalError> load(std::span<const std::byte> bytes);
    [[nodiscard]] float duration() const noexcept;
    [[nodiscard]] bool isAdditive() const noexcept;

  private:
    friend class SkeletalPlayer;
    struct Data;
    explicit AnimationClip(std::shared_ptr<const Data> data);
    std::shared_ptr<const Data> m_data;
};

struct SkeletalLayer {
    const AnimationClip *clip = nullptr;
    float time = 0.0F;
    float weight = 1.0F;
    // One weight per skeleton joint in runtime order, or empty for all joints.
    std::span<const float> joint_weights;
};

class STAR_ANIMATION_API SkeletalPlayer {
  public:
    explicit SkeletalPlayer(const Skeleton &skeleton);
    ~SkeletalPlayer();
    SkeletalPlayer(SkeletalPlayer &&) noexcept;
    SkeletalPlayer &operator=(SkeletalPlayer &&) noexcept;

    // A player owns its scratch buffers and is used by one sampling job at a time.
    // The returned model-space pose remains valid until the next call to sample.
    [[nodiscard]] std::expected<std::span<const math::Mat4>, SkeletalError>
    sample(std::span<const SkeletalLayer> layers);

  private:
    struct State;
    std::unique_ptr<State> m_state;
};

} // namespace star
