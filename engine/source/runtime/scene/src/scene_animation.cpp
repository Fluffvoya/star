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
    std::vector<AnimationClip> clips;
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
    for (const auto &state : result->asset.states) {
        const auto bytes = assets.load(state.clip);
        if (!bytes) {
            return std::unexpected(AnimatorStatus::MissingAsset);
        }
        auto clip = AnimationClip::load(bytes->getBytes());
        if (!clip || clip->isAdditive() || (!state.events.empty() && state.events.back().time >= clip->duration())) {
            return std::unexpected(AnimatorStatus::InvalidAsset);
        }
        const SkeletalLayer probe{&*clip, 0.0F, 1.0F, {}};
        if (!result->sampler.sample(std::span(&probe, 1))) {
            return std::unexpected(AnimatorStatus::InvalidAsset);
        }
        result->clips.push_back(std::move(*clip));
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
        const auto &clip = runtime.clips[index];
        const double duration = clip.duration();
        const auto time = state.loop ? std::fmod(sample.time, duration) : std::min(sample.time, duration);
        layers[count++] = {&clip, static_cast<float>(time), sample.weight, {}};
        if (root) {
            const auto motion =
                runtime.sampler.rootTranslation(clip, *root, sample.previous_time, sample.time, state.loop);
            if (!motion) {
                return false;
            }
            root_delta = root_delta + *motion * sample.weight;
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
