#pragma once

#include "asset-pipeline/export.hpp"
#include "core/math.hpp"

#include <cstddef>
#include <cstdint>
#include <expected>
#include <span>
#include <string>
#include <vector>

namespace star {

struct JointTransform {
    math::Vec3 translation;
    math::Quat rotation;
    math::Vec3 scale{1.0F, 1.0F, 1.0F};
};

struct SourceJoint {
    std::string name;
    std::int16_t parent = -1;
    JointTransform rest;
};

template <typename T> struct JointKey {
    float time = 0.0F;
    T value;
};

struct SourceJointTrack {
    std::vector<JointKey<math::Vec3>> translations;
    std::vector<JointKey<math::Quat>> rotations;
    std::vector<JointKey<math::Vec3>> scales;
};

struct SourceAnimation {
    std::string name;
    float duration = 0.0F;
    std::vector<SourceJointTrack> tracks;
    bool additive = false;
};

struct CookedSkeletalAnimation {
    std::vector<std::byte> skeleton;
    std::vector<std::vector<std::byte>> clips;
    // Source joint index to cooked skeleton joint index.
    std::vector<std::uint16_t> joint_remap;
};

enum class SkeletalCookError { InvalidRig, InvalidClip, ArchiveFailed, AllocationFailed };

// Joints precede their children and use unique nonempty names. Tracks follow source joint order.
// Empty channels inherit the joint's rest transform.
[[nodiscard]] STAR_ASSETPIPELINE_API std::expected<CookedSkeletalAnimation, SkeletalCookError>
cookSkeletalAnimation(std::span<const SourceJoint> joints, std::span<const SourceAnimation> clips);

} // namespace star
