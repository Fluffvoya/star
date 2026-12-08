#include "asset-pipeline/skeletal_cook.hpp"

#include "skeletal_archive.hpp"

#include <ozz/animation/offline/additive_animation_builder.h>
#include <ozz/animation/offline/animation_builder.h>
#include <ozz/animation/offline/raw_animation.h>
#include <ozz/animation/offline/raw_skeleton.h>
#include <ozz/animation/offline/skeleton_builder.h>
#include <ozz/animation/runtime/animation.h>
#include <ozz/animation/runtime/skeleton.h>
#include <ozz/base/io/archive.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <new>
#include <string_view>
#include <unordered_map>

namespace star {
namespace {

using namespace skeletal_archive;

bool finite(math::Vec3 value) { return std::isfinite(value.x) && std::isfinite(value.y) && std::isfinite(value.z); }

bool finite(math::Quat value) {
    const double length_sq = static_cast<double>(value.x) * value.x + static_cast<double>(value.y) * value.y +
                             static_cast<double>(value.z) * value.z + static_cast<double>(value.w) * value.w;
    return std::isfinite(length_sq) && length_sq > 1e-12;
}

ozz::math::Float3 convert(math::Vec3 value) { return {value.x, value.y, value.z}; }

ozz::math::Quaternion convert(math::Quat value) {
    const double length = std::hypot(std::hypot(value.x, value.y), std::hypot(value.z, value.w));
    return {static_cast<float>(value.x / length), static_cast<float>(value.y / length),
            static_cast<float>(value.z / length), static_cast<float>(value.w / length)};
}

template <typename T, typename Output>
bool copyKeys(const std::vector<JointKey<T>> &keys, T rest, float duration, Output &out) {
    if (keys.empty()) {
        out.push_back({0.0F, convert(rest)});
        return true;
    }
    out.reserve(keys.size());
    float previous = -1.0F;
    for (const auto &key : keys) {
        if (!finite(key.value) || !std::isfinite(key.time) || key.time < 0.0F || key.time <= previous ||
            key.time > duration) {
            return false;
        }
        out.push_back({key.time, convert(key.value)});
        previous = key.time;
    }
    return true;
}

template <typename T>
bool saveArchive(const T &asset, const std::array<char, 4> &tag, std::vector<std::byte> &bytes,
                 std::span<const std::byte> metadata = {}) {
    ozz::io::MemoryStream stream;
    ozz::io::OArchive archive(&stream, ozz::kLittleEndian);
    archive << asset;
    const auto size = stream.Size();
    if (size > max_size - header_size - metadata.size() || stream.Seek(0, ozz::io::Stream::kSet) != 0) {
        return false;
    }
    std::vector<std::byte> payload(metadata.begin(), metadata.end());
    payload.resize(metadata.size() + size);
    if (stream.Read(payload.data() + metadata.size(), size) != size) {
        return false;
    }
    const auto magic = std::as_bytes(std::span(tag));
    bytes.reserve(header_size + payload.size());
    bytes.insert(bytes.end(), magic.begin(), magic.end());
    append(bytes, static_cast<std::uint32_t>(header_size + payload.size()));
    append(bytes, checksum(payload, checksum(magic)));
    bytes.insert(bytes.end(), payload.begin(), payload.end());
    return true;
}

} // namespace

std::expected<CookedSkeletalAnimation, SkeletalCookError>
cookSkeletalAnimation(std::span<const SourceJoint> joints, std::span<const SourceAnimation> clips) {
    if (joints.empty() || joints.size() > ozz::animation::Skeleton::kMaxJoints) {
        return std::unexpected(SkeletalCookError::InvalidRig);
    }
    try {
        using ozz::animation::offline::RawSkeleton;
        RawSkeleton raw_skeleton;
        std::vector<std::size_t> children(joints.size(), 0);
        std::unordered_map<std::string_view, std::size_t> names;
        std::size_t roots = 0;
        for (std::size_t index = 0; index < joints.size(); ++index) {
            const auto &joint = joints[index];
            if (joint.name.empty() || joint.name.size() > 255 || joint.name.find('\0') != std::string::npos ||
                !names.try_emplace(joint.name, index).second || joint.parent < -1 ||
                joint.parent >= static_cast<std::int16_t>(index) || !finite(joint.rest.translation) ||
                !finite(joint.rest.rotation) || !finite(joint.rest.scale)) {
                return std::unexpected(SkeletalCookError::InvalidRig);
            }
            if (joint.parent == -1) {
                ++roots;
            } else {
                ++children[static_cast<std::size_t>(joint.parent)];
            }
        }
        raw_skeleton.roots.reserve(roots);
        std::vector<RawSkeleton::Joint *> built(joints.size());
        for (std::size_t index = 0; index < joints.size(); ++index) {
            const auto &joint = joints[index];
            auto &siblings =
                joint.parent == -1 ? raw_skeleton.roots : built[static_cast<std::size_t>(joint.parent)]->children;
            auto &raw = siblings.emplace_back();
            raw.name.assign(joint.name.data(), joint.name.size());
            raw.transform = {convert(joint.rest.translation), convert(joint.rest.rotation), convert(joint.rest.scale)};
            raw.children.reserve(children[index]);
            built[index] = &raw;
        }

        const auto skeleton = ozz::animation::offline::SkeletonBuilder{}(raw_skeleton);
        if (!skeleton) {
            return std::unexpected(SkeletalCookError::InvalidRig);
        }
        CookedSkeletalAnimation result;
        if (!saveArchive(*skeleton, skeleton_tag, result.skeleton)) {
            return std::unexpected(SkeletalCookError::ArchiveFailed);
        }
        std::vector<std::byte> clip_metadata;
        append(clip_metadata, read<std::uint64_t>(result.skeleton, 8));

        result.joint_remap.resize(joints.size());
        for (std::size_t index = 0; index < joints.size(); ++index) {
            result.joint_remap[names.at(skeleton->joint_names()[index])] = static_cast<std::uint16_t>(index);
        }
        result.clips.reserve(clips.size());
        for (const auto &source : clips) {
            if (!std::isfinite(source.duration) || source.duration <= 0.0F || source.tracks.size() != joints.size() ||
                source.name.size() > 255 || source.name.find('\0') != std::string::npos) {
                return std::unexpected(SkeletalCookError::InvalidClip);
            }
            ozz::animation::offline::RawAnimation raw;
            raw.name.assign(source.name.data(), source.name.size());
            raw.duration = source.duration;
            raw.tracks.resize(joints.size());
            for (std::size_t index = 0; index < joints.size(); ++index) {
                const auto &track = source.tracks[index];
                const auto &rest = joints[index].rest;
                auto &out = raw.tracks[result.joint_remap[index]];
                if (!copyKeys(track.translations, rest.translation, raw.duration, out.translations) ||
                    !copyKeys(track.rotations, rest.rotation, raw.duration, out.rotations) ||
                    !copyKeys(track.scales, rest.scale, raw.duration, out.scales)) {
                    return std::unexpected(SkeletalCookError::InvalidClip);
                }
            }

            ozz::animation::offline::RawAnimation additive;
            if (source.additive && !ozz::animation::offline::AdditiveAnimationBuilder{}(raw, &additive)) {
                return std::unexpected(SkeletalCookError::InvalidClip);
            }
            const auto runtime = ozz::animation::offline::AnimationBuilder{}(source.additive ? additive : raw);
            if (!runtime) {
                return std::unexpected(SkeletalCookError::InvalidClip);
            }
            auto &bytes = result.clips.emplace_back();
            if (!saveArchive(*runtime, source.additive ? additive_tag : clip_tag, bytes, clip_metadata)) {
                return std::unexpected(SkeletalCookError::ArchiveFailed);
            }
        }
        return result;
    } catch (const std::bad_alloc &) {
        return std::unexpected(SkeletalCookError::AllocationFailed);
    }
}

} // namespace star
