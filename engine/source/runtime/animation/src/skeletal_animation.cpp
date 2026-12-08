#include "animation/skeletal_animation.hpp"

#include "skeletal_archive.hpp"

#include <ozz/animation/runtime/animation.h>
#include <ozz/animation/runtime/blending_job.h>
#include <ozz/animation/runtime/ik_two_bone_job.h>
#include <ozz/animation/runtime/local_to_model_job.h>
#include <ozz/animation/runtime/sampling_job.h>
#include <ozz/animation/runtime/skeleton.h>
#include <ozz/base/containers/vector.h>
#include <ozz/base/io/archive.h>
#include <ozz/base/maths/simd_quaternion.h>
#include <ozz/base/maths/soa_transform.h>

#include <algorithm>
#include <cmath>
#include <limits>
#include <new>
#include <utility>
#include <vector>

namespace star {
namespace {

using namespace skeletal_archive;

bool hasTag(std::span<const std::byte> bytes, const std::array<char, 4> &tag) {
    return bytes.size() >= header_size && std::ranges::equal(bytes.first(tag.size()), std::as_bytes(std::span(tag)));
}

template <typename T> bool loadPayload(std::span<const std::byte> file, std::size_t metadata_size, T &out) {
    if (file.size() <= header_size + metadata_size || file.size() > max_size ||
        read<std::uint32_t>(file, 4) != file.size() ||
        read<std::uint64_t>(file, 8) != checksum(file.subspan(header_size), checksum(file.first(4)))) {
        return false;
    }

    const auto bytes = file.subspan(header_size + metadata_size);
    if (bytes.size() < 32 || bytes[0] != static_cast<std::byte>(ozz::kLittleEndian)) {
        return false;
    }
    ozz::io::MemoryStream stream;
    if (stream.Write(bytes.data(), bytes.size()) != bytes.size() || stream.Seek(0, ozz::io::Stream::kSet) != 0) {
        return false;
    }
    ozz::io::IArchive archive(&stream);
    if (!archive.TestTag<T>()) {
        return false;
    }
    archive >> out;
    return static_cast<std::size_t>(stream.Tell()) == bytes.size();
}

math::Mat4 toMatrix(const ozz::math::Float4x4 &model) {
    math::Mat4 result;
    for (std::size_t column = 0; column < result.columns.size(); ++column) {
        std::array<float, 4> value{};
        ozz::math::StorePtrU(model.cols[column], value.data());
        result.columns[column] = {value[0], value[1], value[2], value[3]};
    }
    return result;
}

bool validLayer(const SkeletalLayer &layer, std::size_t joint_count) {
    return layer.clip != nullptr && std::isfinite(layer.time) && layer.time >= 0.0F && std::isfinite(layer.weight) &&
           layer.weight >= 0.0F && layer.weight <= 1.0F &&
           (layer.joint_weights.empty() ||
            (layer.joint_weights.size() == joint_count &&
             std::ranges::all_of(layer.joint_weights, [](float value) { return value >= 0.0F && value <= 1.0F; })));
}

bool finite(math::Vec3 value) { return std::isfinite(value.x) && std::isfinite(value.y) && std::isfinite(value.z); }

bool validConstraint(const TwoBoneConstraint &ik, const ozz::animation::Skeleton &skeleton) {
    const auto parents = skeleton.joint_parents();
    return ik.start < parents.size() && ik.middle < parents.size() && ik.end < parents.size() &&
           parents[ik.middle] == ik.start && parents[ik.end] == ik.middle && finite(ik.target) && finite(ik.pole) &&
           finite(ik.middle_axis) && std::abs(math::lengthSquared(ik.middle_axis) - 1.0F) < 1e-4F &&
           ik.weight >= 0.0F && ik.weight <= 1.0F;
}

void applyCorrection(ozz::math::SoaQuaternion &group, int lane, const ozz::math::SimdQuaternion &correction) {
    using namespace ozz::math;
    const SimdFloat4 packed[4]{group.x, group.y, group.z, group.w};
    SimdFloat4 lanes[4];
    Transpose4x4(packed, lanes);
    const SimdQuaternion rotation{lanes[lane]};
    lanes[lane] = (rotation * correction).xyzw;
    SimdFloat4 corrected[4];
    Transpose4x4(lanes, corrected);
    group = {corrected[0], corrected[1], corrected[2], corrected[3]};
}

bool applyConstraint(const TwoBoneConstraint &constraint, ozz::span<const ozz::math::Float4x4> models,
                     ozz::span<ozz::math::SoaTransform> locals) {
    using ozz::math::simd_float4::Load;
    ozz::math::SimdQuaternion start;
    ozz::math::SimdQuaternion middle;
    ozz::animation::IKTwoBoneJob job;
    job.start_joint = &models[constraint.start];
    job.mid_joint = &models[constraint.middle];
    job.end_joint = &models[constraint.end];
    job.target = Load(constraint.target.x, constraint.target.y, constraint.target.z, 0.0F);
    job.pole_vector = Load(constraint.pole.x, constraint.pole.y, constraint.pole.z, 0.0F);
    job.mid_axis = Load(constraint.middle_axis.x, constraint.middle_axis.y, constraint.middle_axis.z, 0.0F);
    job.weight = constraint.weight;
    job.start_joint_correction = &start;
    job.mid_joint_correction = &middle;
    if (!job.Run()) {
        return false;
    }
    applyCorrection(locals[constraint.start / 4].rotation, constraint.start % 4, start);
    applyCorrection(locals[constraint.middle / 4].rotation, constraint.middle % 4, middle);
    return true;
}

} // namespace

struct Skeleton::Data {
    ozz::animation::Skeleton skeleton;
    std::uint64_t identity = 0;
};

struct AnimationClip::Data {
    ozz::animation::Animation animation;
    std::uint64_t skeleton_identity = 0;
    bool additive = false;
};

Skeleton::Skeleton(std::shared_ptr<const Data> data) : m_data(std::move(data)) {}

std::expected<Skeleton, SkeletalError> Skeleton::load(std::span<const std::byte> bytes) {
    try {
        auto data = std::make_shared<Data>();
        if (!hasTag(bytes, skeleton_tag) || !loadPayload(bytes, 0, data->skeleton) ||
            data->skeleton.num_joints() <= 0 || data->skeleton.num_joints() > ozz::animation::Skeleton::kMaxJoints) {
            return std::unexpected(SkeletalError::InvalidArchive);
        }
        data->identity = read<std::uint64_t>(bytes, 8);
        return Skeleton(std::move(data));
    } catch (const std::bad_alloc &) {
        return std::unexpected(SkeletalError::AllocationFailed);
    }
}

std::size_t Skeleton::jointCount() const noexcept { return static_cast<std::size_t>(m_data->skeleton.num_joints()); }

std::string_view Skeleton::jointName(std::size_t joint) const noexcept {
    return joint < jointCount() ? m_data->skeleton.joint_names()[joint] : std::string_view{};
}

std::int16_t Skeleton::jointParent(std::size_t joint) const noexcept {
    return joint < jointCount() ? m_data->skeleton.joint_parents()[joint] : static_cast<std::int16_t>(-1);
}

AnimationClip::AnimationClip(std::shared_ptr<const Data> data) : m_data(std::move(data)) {}

std::expected<AnimationClip, SkeletalError> AnimationClip::load(std::span<const std::byte> bytes) {
    try {
        auto data = std::make_shared<Data>();
        data->additive = hasTag(bytes, additive_tag);
        if ((!data->additive && !hasTag(bytes, clip_tag)) ||
            !loadPayload(bytes, sizeof(std::uint64_t), data->animation) || !std::isfinite(data->animation.duration()) ||
            data->animation.duration() <= 0.0F || data->animation.num_tracks() <= 0 ||
            data->animation.num_tracks() > ozz::animation::Skeleton::kMaxJoints) {
            return std::unexpected(SkeletalError::InvalidArchive);
        }
        data->skeleton_identity = read<std::uint64_t>(bytes, header_size);
        return AnimationClip(std::move(data));
    } catch (const std::bad_alloc &) {
        return std::unexpected(SkeletalError::AllocationFailed);
    }
}

float AnimationClip::duration() const noexcept { return m_data->animation.duration(); }
bool AnimationClip::isAdditive() const noexcept { return m_data->additive; }

struct SkeletalPlayer::State {
    struct LayerScratch {
        explicit LayerScratch(int joints, std::size_t groups) : context(joints), locals(groups) {}

        std::weak_ptr<const AnimationClip::Data> clip;
        ozz::animation::SamplingJob::Context context;
        ozz::vector<ozz::math::SoaTransform> locals;
        ozz::math::SimdFloat4 weights[ozz::animation::Skeleton::kMaxSoAJoints]{};
    };

    explicit State(const Skeleton &rig)
        : skeleton(rig.m_data), locals(static_cast<std::size_t>(skeleton->skeleton.num_soa_joints())),
          models(rig.jointCount()), pose(rig.jointCount()) {}

    std::shared_ptr<const Skeleton::Data> skeleton;
    std::vector<std::unique_ptr<LayerScratch>> scratch;
    ozz::vector<ozz::math::SoaTransform> locals;
    ozz::vector<ozz::math::Float4x4> models;
    std::vector<math::Mat4> pose;
};

SkeletalPlayer::SkeletalPlayer(const Skeleton &skeleton) : m_state(std::make_unique<State>(skeleton)) {}
SkeletalPlayer::~SkeletalPlayer() = default;
SkeletalPlayer::SkeletalPlayer(SkeletalPlayer &&) noexcept = default;
SkeletalPlayer &SkeletalPlayer::operator=(SkeletalPlayer &&) noexcept = default;

std::expected<std::span<const math::Mat4>, SkeletalError>
SkeletalPlayer::sample(std::span<const SkeletalLayer> layers, std::span<const TwoBoneConstraint> constraints) {
    constexpr std::size_t max_layers = 32;
    if (!m_state || layers.size() > max_layers) {
        return std::unexpected(SkeletalError::InvalidInput);
    }
    auto &state = *m_state;
    const auto &skeleton = state.skeleton->skeleton;
    if (constraints.size() > state.pose.size() || !std::ranges::all_of(constraints, [&](const auto &constraint) {
            return validConstraint(constraint, skeleton);
        })) {
        return std::unexpected(SkeletalError::InvalidInput);
    }
    for (const auto &layer : layers) {
        if (!validLayer(layer, state.pose.size())) {
            return std::unexpected(SkeletalError::InvalidInput);
        }
        if (layer.clip->m_data->skeleton_identity != state.skeleton->identity ||
            layer.clip->m_data->animation.num_tracks() != skeleton.num_joints()) {
            return std::unexpected(SkeletalError::IncompatibleSkeleton);
        }
    }

    try {
        std::array<ozz::animation::BlendingJob::Layer, max_layers> normal;
        std::array<ozz::animation::BlendingJob::Layer, max_layers> additive;
        std::size_t normal_count = 0;
        std::size_t additive_count = 0;
        while (state.scratch.size() < layers.size()) {
            state.scratch.push_back(std::make_unique<State::LayerScratch>(skeleton.num_joints(), state.locals.size()));
        }
        for (std::size_t index = 0; index < layers.size(); ++index) {
            const auto &layer = layers[index];
            auto &scratch = *state.scratch[index];
            const auto &clip = layer.clip->m_data;
            if (scratch.clip.lock() != clip) {
                scratch.context.Invalidate();
                scratch.clip = clip;
            }
            ozz::animation::SamplingJob sampling;
            sampling.animation = &clip->animation;
            sampling.context = &scratch.context;
            sampling.ratio = std::min(layer.time, layer.clip->duration()) / layer.clip->duration();
            sampling.output = ozz::make_span(scratch.locals);
            if (!sampling.Run()) {
                return std::unexpected(SkeletalError::SamplingFailed);
            }
            auto &destination = clip->additive ? additive[additive_count++] : normal[normal_count++];
            destination.weight = layer.weight;
            destination.transform = ozz::make_span(scratch.locals);
            if (!layer.joint_weights.empty()) {
                for (std::size_t group = 0; group < state.locals.size(); ++group) {
                    std::array<float, 4> weights{};
                    const auto first = group * weights.size();
                    std::ranges::copy(layer.joint_weights.subspan(
                                          first, std::min(weights.size(), layer.joint_weights.size() - first)),
                                      weights.begin());
                    scratch.weights[group] = ozz::math::simd_float4::LoadPtrU(weights.data());
                }
                destination.joint_weights = {scratch.weights, state.locals.size()};
            }
        }

        ozz::animation::BlendingJob blend;
        blend.layers = {normal.data(), normal_count};
        blend.additive_layers = {additive.data(), additive_count};
        blend.rest_pose = skeleton.joint_rest_poses();
        blend.output = ozz::make_span(state.locals);
        ozz::animation::LocalToModelJob local_to_model;
        local_to_model.skeleton = &skeleton;
        local_to_model.input = ozz::make_span(state.locals);
        local_to_model.output = ozz::make_span(state.models);
        if (!blend.Run() || !local_to_model.Run()) {
            return std::unexpected(SkeletalError::SamplingFailed);
        }
        for (const auto &constraint : constraints) {
            if (!applyConstraint(constraint, ozz::make_span(state.models), ozz::make_span(state.locals))) {
                return std::unexpected(SkeletalError::SamplingFailed);
            }
            local_to_model.from = constraint.start;
            if (!local_to_model.Run()) {
                return std::unexpected(SkeletalError::SamplingFailed);
            }
        }
        std::ranges::transform(state.models, state.pose.begin(), toMatrix);
        return std::span<const math::Mat4>(state.pose);
    } catch (const std::bad_alloc &) {
        return std::unexpected(SkeletalError::AllocationFailed);
    }
}

std::expected<math::Vec3, SkeletalError> SkeletalPlayer::rootTranslation(const AnimationClip &clip, std::size_t joint,
                                                                         double previous, double current, bool loop) {
    if (!m_state || joint >= m_state->pose.size() || m_state->skeleton->skeleton.joint_parents()[joint] != -1 ||
        !std::isfinite(previous) || !std::isfinite(current) || previous < 0.0 || current < previous ||
        clip.isAdditive()) {
        return std::unexpected(SkeletalError::InvalidInput);
    }
    const double duration = clip.duration();
    const auto position = [&](double time) -> std::expected<math::Vec3, SkeletalError> {
        const SkeletalLayer layer{&clip, static_cast<float>(time), 1.0F, {}};
        const auto pose = sample(std::span(&layer, 1));
        if (!pose) {
            return std::unexpected(pose.error());
        }
        const auto &column = (*pose)[joint].columns[3];
        return math::Vec3{column.x, column.y, column.z};
    };
    const auto start = position(loop ? std::fmod(previous, duration) : std::min(previous, duration));
    if (!start) {
        return std::unexpected(start.error());
    }
    const auto end = position(loop ? std::fmod(current, duration) : std::min(current, duration));
    if (!end) {
        return std::unexpected(end.error());
    }
    auto delta = *end - *start;
    if (loop) {
        const auto cycles = std::floor(current / duration) - std::floor(previous / duration);
        if (!std::isfinite(cycles) || cycles > std::numeric_limits<float>::max()) {
            return std::unexpected(SkeletalError::InvalidInput);
        }
        if (cycles > 0.0) {
            const auto first = position(0.0);
            const auto last = position(duration);
            if (!first || !last) {
                return std::unexpected(first ? last.error() : first.error());
            }
            delta = delta + (*last - *first) * static_cast<float>(cycles);
        }
    }
    if (!finite(delta)) {
        return std::unexpected(SkeletalError::SamplingFailed);
    }
    return delta;
}

} // namespace star
