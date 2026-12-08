#include "scene_animation.hpp"

#ifdef STAR_WITH_SKELETAL_ANIMATION
#include "animation/animation_graph_asset.hpp"
#include "animation/skeletal_animation.hpp"
#include "asset/asset_manager.hpp"
#include "jobs/jobs.hpp"
#include <cmath>
#endif

#include <algorithm>
#include <utility>

namespace star {

struct Animator::State {
#ifdef STAR_WITH_SKELETAL_ANIMATION
    struct StateClips {
        AnimationClip reference;
        std::vector<AnimationClip> blend;
        std::vector<AnimationClip> layers;
    };

    State(AssetManager &manager, Guid graph_guid, Guid skeleton_guid, AnimationGraphAsset definition,
          AnimationGraphPlayer player, const Skeleton &rig)
        : assets(&manager), graph_asset(graph_guid), skeleton_asset(skeleton_guid), asset(std::move(definition)),
          graph(std::move(player)), sampler(rig), entered(asset.states.size()) {}

    AssetManager *assets;
    Guid graph_asset;
    Guid skeleton_asset;
    AnimationGraphAsset asset;
    AnimationGraphPlayer graph;
    SkeletalPlayer sampler;
    std::vector<StateClips> clips;
    std::vector<bool> entered;
    math::Vec3 rest_root;
#endif
    std::vector<math::Mat4> pose;
    std::vector<std::string> events;
    math::Vec3 root_delta;
};

Animator::Animator() = default;
Animator::~Animator() = default;
Animator::Animator(Animator &&) noexcept = default;
Animator &Animator::operator=(Animator &&) noexcept = default;

Animator::Animator(const Animator &source)
    : graph(source.graph), skeleton(source.skeleton), speed(source.speed), preview(source.preview) {}

Animator &Animator::operator=(const Animator &source) {
    if (this != &source) {
        *this = Animator(source);
    }
    return *this;
}

bool Animator::setFloat(std::size_t slot, float value) noexcept { return setParameter(slot, value); }
bool Animator::setInteger(std::size_t slot, std::int64_t value) noexcept { return setParameter(slot, value); }
bool Animator::setBool(std::size_t slot, bool value) noexcept { return setParameter(slot, value); }
bool Animator::trigger(std::size_t slot) noexcept { return setParameter(slot, std::monostate{}); }

#ifdef STAR_WITH_SKELETAL_ANIMATION
namespace {

AnimationParameter toAnimationParameter(const auto &parameter) {
    return std::visit(
        [](auto value) -> AnimationParameter {
            if constexpr (std::same_as<decltype(value), std::monostate>) {
                return AnimationTrigger{true};
            } else {
                return value;
            }
        },
        parameter);
}

} // namespace
#endif

bool Animator::setParameter(std::size_t slot, Parameter value) noexcept {
    try {
#ifdef STAR_WITH_SKELETAL_ANIMATION
        if (m_runtime && m_runtime->graph_asset == graph && m_runtime->skeleton_asset == skeleton) {
            return m_runtime->graph.setParameter(slot, toAnimationParameter(value)).has_value();
        }
#endif
        const auto existing = std::ranges::find(m_pending, slot, &std::pair<std::size_t, Parameter>::first);
        if (existing != m_pending.end()) {
            existing->second = value;
        } else {
            m_pending.emplace_back(slot, value);
        }
        return true;
    } catch (...) {
        return false;
    }
}

std::span<const math::Mat4> Animator::pose() const noexcept {
    return m_runtime && m_status == AnimatorStatus::Ready ? std::span<const math::Mat4>(m_runtime->pose)
                                                          : std::span<const math::Mat4>();
}

std::span<const std::string> Animator::events() const noexcept {
    return m_runtime && m_status == AnimatorStatus::Ready ? std::span<const std::string>(m_runtime->events)
                                                          : std::span<const std::string>();
}

math::Vec3 Animator::rootMotion() const noexcept {
    return m_runtime && m_status == AnimatorStatus::Ready ? m_runtime->root_delta : math::Vec3{};
}

#ifdef STAR_WITH_SKELETAL_ANIMATION
namespace {

auto readGraph(std::span<const std::byte> bytes) {
    using namespace serialization;
    auto archive = readBinary(bytes);
    if (!archive) {
        const auto *source = reinterpret_cast<const char *>(bytes.data());
        archive = readYaml(bytes.empty() ? std::string_view{} : std::string_view(source, bytes.size()));
    }
    return archive.and_then(readAnimationGraph);
}

math::Vec3 translation(const math::Mat4 &matrix) {
    const auto &column = matrix.columns[3];
    return {column.x, column.y, column.z};
}

template <typename State>
std::expected<std::unique_ptr<State>, AnimatorStatus> loadState(AssetManager &assets, Guid graph_id, Guid skeleton_id) {
    const auto graph_blob = assets.load(graph_id);
    const auto skeleton_blob = assets.load(skeleton_id);
    if (!graph_blob || !skeleton_blob) {
        return std::unexpected(AnimatorStatus::MissingAsset);
    }
    auto definition = readGraph(graph_blob->getBytes());
    const auto skeleton = Skeleton::load(skeleton_blob->getBytes());
    if (!definition || !skeleton) {
        return std::unexpected(AnimatorStatus::InvalidAsset);
    }
    if (const auto root = definition->root_motion_joint;
        root && (*root >= skeleton->jointCount() || skeleton->jointParent(*root) != -1)) {
        return std::unexpected(AnimatorStatus::InvalidAsset);
    }
    auto graph = AnimationGraphPlayer::create(std::move(definition->graph));
    if (!graph) {
        return std::unexpected(AnimatorStatus::InvalidAsset);
    }
    auto result =
        std::make_unique<State>(assets, graph_id, skeleton_id, std::move(*definition), std::move(*graph), *skeleton);
    result->clips.reserve(result->asset.states.size());
    const auto load_clip = [&](Guid id, bool allow_additive) -> std::expected<AnimationClip, AnimatorStatus> {
        const auto bytes = assets.load(id);
        if (!bytes) {
            return std::unexpected(AnimatorStatus::MissingAsset);
        }
        auto clip = AnimationClip::load(bytes->getBytes());
        if (!clip || (!allow_additive && clip->isAdditive())) {
            return std::unexpected(AnimatorStatus::InvalidAsset);
        }
        const SkeletalLayer probe{&*clip, 0.0F, 1.0F, {}};
        if (!result->sampler.sample(std::span(&probe, 1))) {
            return std::unexpected(AnimatorStatus::InvalidAsset);
        }
        return std::move(*clip);
    };
    for (const auto &state : result->asset.states) {
        auto reference = load_clip(state.clip, false);
        if (!reference) {
            return std::unexpected(reference.error());
        }
        if (!state.events.empty() && state.events.back().time >= reference->duration()) {
            return std::unexpected(AnimatorStatus::InvalidAsset);
        }
        auto &clips = result->clips.emplace_back(typename State::StateClips{std::move(*reference), {}, {}});
        if (state.blend_space) {
            for (const auto id : state.blend_space->clips) {
                auto clip = load_clip(id, false);
                if (!clip) {
                    return std::unexpected(clip.error());
                }
                clips.blend.push_back(std::move(*clip));
            }
        }
        for (const auto &layer : state.layers) {
            if (!layer.mask.empty() && layer.mask.size() != skeleton->jointCount()) {
                return std::unexpected(AnimatorStatus::InvalidAsset);
            }
            auto clip = load_clip(layer.clip, true);
            if (!clip) {
                return std::unexpected(clip.error());
            }
            clips.layers.push_back(std::move(*clip));
        }
    }
    if (const auto root = result->asset.root_motion_joint) {
        const auto rest = result->sampler.sample({});
        if (!rest) {
            return std::unexpected(AnimatorStatus::InvalidAsset);
        }
        result->rest_root = translation((*rest)[*root]);
    }
    return result;
}

float numericParameter(std::span<const AnimationParameter> parameters, std::size_t index) {
    if (const auto *real = std::get_if<float>(&parameters[index])) {
        return *real;
    }
    return static_cast<float>(std::get<std::int64_t>(parameters[index]));
}

template <typename State> bool advance(State &runtime, float dt) {
    const auto sampled = runtime.graph.advance(dt);
    if (!sampled) {
        return false;
    }

    std::array<SkeletalLayer, 32> layers;
    std::size_t count = 0;
    std::vector<std::string> events;
    math::Vec3 root_delta;
    const auto root = runtime.asset.root_motion_joint;
    for (const auto &sample : *sampled) {
        const auto index = sample.state;
        if (sample.weight <= 0.0F) {
            runtime.entered[index] = false;
            continue;
        }
        const auto &state = runtime.asset.states[index];
        const auto &clips = runtime.clips[index];
        const double duration = clips.reference.duration();
        const auto parameters = runtime.graph.parameters();
        const auto timeFor = [&](const AnimationClip &clip, double time) {
            return time * (static_cast<double>(clip.duration()) / duration);
        };
        const auto currentTime = [&](const AnimationClip &clip) {
            const auto time = timeFor(clip, sample.time);
            const double length = clip.duration();
            return static_cast<float>(state.loop ? std::fmod(time, length) : std::min(time, length));
        };
        const auto addBase = [&](const AnimationClip &clip, float factor) {
            const auto weight = sample.weight * factor;
            layers[count++] = {&clip, currentTime(clip), weight, {}};
            if (root) {
                const auto motion = runtime.sampler.rootTranslation(clip, *root, timeFor(clip, sample.previous_time),
                                                                    timeFor(clip, sample.time), state.loop);
                if (!motion) {
                    return false;
                }
                root_delta = root_delta + *motion * weight;
            }
            return true;
        };
        if (const auto &blend = state.blend_space) {
            const float x = numericParameter(parameters, blend->x_parameter);
            const auto weights =
                blend->y_parameter
                    ? evaluateBlendSpace(blend->x, blend->y, {x, numericParameter(parameters, *blend->y_parameter)})
                    : evaluateBlendSpace(blend->x, x);
            if (!weights) {
                return false;
            }
            for (const auto &candidate : weights->active()) {
                if (!addBase(clips.blend[candidate.index], candidate.weight)) {
                    return false;
                }
            }
        } else if (!addBase(clips.reference, 1.0F)) {
            return false;
        }
        for (std::size_t layer = 0; layer < state.layers.size(); ++layer) {
            const auto &source = state.layers[layer];
            const auto &clip = clips.layers[layer];
            const float control =
                source.parameter ? std::clamp(numericParameter(parameters, *source.parameter), 0.0F, 1.0F) : 1.0F;
            const float weight = source.weight * sample.weight * control;
            if (weight > 0.0F) {
                layers[count++] = {&clip, currentTime(clip), weight, source.mask};
            }
        }
        const auto emitted = collectAnimationEvents(
            state.events, duration, runtime.entered[index] ? sample.previous_time : -1.0, sample.time, state.loop);
        if (!emitted) {
            return false;
        }
        for (const auto event : *emitted) {
            events.push_back(state.events[event].name);
        }
        runtime.entered[index] = true;
    }

    const auto pose = runtime.sampler.sample(std::span(layers).first(count));
    if (!pose) {
        return false;
    }
    runtime.pose.assign(pose->begin(), pose->end());
    if (root) {
        const auto offset = translation(runtime.pose[*root]) - runtime.rest_root;
        for (auto &matrix : runtime.pose) {
            auto &column = matrix.columns[3];
            column.x -= offset.x;
            column.y -= offset.y;
            column.z -= offset.z;
        }
    }
    runtime.root_delta = root_delta;
    runtime.events = std::move(events);
    return true;
}

} // namespace
#endif

std::expected<void, SceneError> SceneAnimationAccess::update(Scene &scene, AssetManager *assets, float delta,
                                                             bool playing) noexcept {
#ifdef STAR_WITH_SKELETAL_ANIMATION
    struct Work {
        Animator *component;
        float delta;
        bool ready = false;
    };
    try {
        std::vector<Work> work;
        bool out_of_memory = false;
        const auto gathered = scene.each<Animator>([&](ObjectHandle handle, Animator &animator) noexcept {
            try {
                const auto *object = scene.findObject(handle);
                if ((!playing && !animator.preview) || !object || !object->isActiveInHierarchy() ||
                    object->isPendingDestroy() || !animator.graph.isValid() || !animator.skeleton.isValid()) {
                    animator.m_status = AnimatorStatus::Idle;
                    return;
                }
                if (!assets) {
                    animator.m_status = AnimatorStatus::MissingAsset;
                    return;
                }
                const auto &runtime = animator.m_runtime;
                if (!runtime || runtime->assets != assets || runtime->graph_asset != animator.graph ||
                    runtime->skeleton_asset != animator.skeleton) {
                    auto loaded = loadState<Animator::State>(*assets, animator.graph, animator.skeleton);
                    if (!loaded) {
                        animator.m_status = loaded.error();
                        return;
                    }
                    animator.m_runtime = std::move(*loaded);
                }
                for (const auto &[slot, value] : animator.m_pending) {
                    static_cast<void>(animator.m_runtime->graph.setParameter(slot, toAnimationParameter(value)));
                }
                animator.m_pending.clear();
                work.push_back({&animator, delta * animator.speed});
            } catch (...) {
                out_of_memory = true;
            }
        });
        if (!gathered) {
            return std::unexpected(gathered.error());
        }
        if (out_of_memory) {
            return std::unexpected(SceneError::ResourceExhausted);
        }
        if (!work.empty()) {
            Jobs::parallelFor(work, 1, [](Work &item) noexcept {
                try {
                    item.ready = advance(*item.component->m_runtime, item.delta);
                } catch (...) {
                    item.ready = false;
                }
            }).wait();
        }
        for (auto &item : work) {
            item.component->m_status = item.ready ? AnimatorStatus::Ready : AnimatorStatus::SamplingFailed;
        }
        return {};
    } catch (...) {
        return std::unexpected(SceneError::ResourceExhausted);
    }
#else
    static_cast<void>(scene);
    static_cast<void>(assets);
    static_cast<void>(delta);
    static_cast<void>(playing);
    return {};
#endif
}

std::expected<void, SceneError> SceneAnimationAccess::reset(Scene &scene) noexcept {
    return scene.each<Animator>([](ObjectHandle, Animator &animator) noexcept {
        animator.m_runtime.reset();
        animator.m_pending.clear();
        animator.m_status = AnimatorStatus::Idle;
    });
}

} // namespace star
