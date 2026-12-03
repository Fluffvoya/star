#include "physics/physics_scene_3d.hpp"

#include "jobs/jobs.hpp"

#include <Jolt/Jolt.h>

#include <Jolt/Core/Factory.h>
#include <Jolt/Core/JobSystemWithBarrier.h>
#include <Jolt/Core/TempAllocator.h>
#include <Jolt/Physics/Body/BodyCreationSettings.h>
#include <Jolt/Physics/Body/BodyFilter.h>
#include <Jolt/Physics/Body/BodyLock.h>
#include <Jolt/Physics/Collision/CastResult.h>
#include <Jolt/Physics/Collision/ContactListener.h>
#include <Jolt/Physics/Collision/RayCast.h>
#include <Jolt/Physics/Collision/Shape/BoxShape.h>
#include <Jolt/Physics/Collision/Shape/CapsuleShape.h>
#include <Jolt/Physics/Collision/Shape/CylinderShape.h>
#include <Jolt/Physics/Collision/Shape/SphereShape.h>
#include <Jolt/Physics/PhysicsSystem.h>
#include <Jolt/RegisterTypes.h>

#include <algorithm>
#include <cmath>
#include <condition_variable>
#include <mutex>
#include <new>
#include <tuple>
#include <utility>
#include <vector>

namespace star::physics3d {
namespace {

constexpr JPH::ObjectLayer static_layer = 0;
constexpr JPH::ObjectLayer moving_layer = 1;
constexpr unsigned body_capacity = 4096;

JPH::Vec3 toJolt(math::Vec3 value) { return {value.x, value.y, value.z}; }
JPH::RVec3 toJoltPosition(math::Vec3 value) { return {value.x, value.y, value.z}; }

math::Vec3 fromJolt(JPH::Vec3Arg value) { return {value.GetX(), value.GetY(), value.GetZ()}; }
math::Vec3 fromJoltPosition(JPH::RVec3Arg value) {
    return {static_cast<float>(value.GetX()), static_cast<float>(value.GetY()), static_cast<float>(value.GetZ())};
}

bool isFinite(math::Vec3 value) { return std::isfinite(value.x) && std::isfinite(value.y) && std::isfinite(value.z); }
bool isPositive(float value) { return std::isfinite(value) && value > 0.0F; }

class JoltRuntime final {
  public:
    JoltRuntime() {
        JPH::RegisterDefaultAllocator();
        JPH::Factory::sInstance = new JPH::Factory;
        JPH::RegisterTypes();
    }

    ~JoltRuntime() {
        JPH::UnregisterTypes();
        delete JPH::Factory::sInstance;
        JPH::Factory::sInstance = nullptr;
    }
};

class JoltJobs final : public JPH::JobSystemWithBarrier {
  public:
    JoltJobs() : JPH::JobSystemWithBarrier(JPH::cMaxPhysicsBarriers) {}

    int GetMaxConcurrency() const override { return static_cast<int>(Jobs::getWorkerCount()) + 1; }

    JobHandle CreateJob(const char *name, JPH::ColorArg color, const JobFunction &function,
                        JPH::uint32 dependencies) override {
        auto *job = new Job(name, color, this, function, dependencies);
        JobHandle handle(job);
        if (dependencies == 0) {
            QueueJob(job);
        }
        return handle;
    }

    void drain() {
        std::unique_lock lock(m_mutex);
        m_idle.wait(lock, [this] { return m_pending == 0; });
    }

  private:
    void QueueJob(Job *job) override {
        job->AddRef();
        {
            const std::lock_guard lock(m_mutex);
            ++m_pending;
        }
        const auto run = [this, job] {
            job->Execute();
            job->Release();
            const std::lock_guard lock(m_mutex);
            if (--m_pending == 0) {
                m_idle.notify_all();
            }
        };
        try {
            static_cast<void>(Jobs::run(run, JobPriority::High));
        } catch (...) {
            run();
        }
    }

    void QueueJobs(Job **jobs, JPH::uint count) override {
        for (JPH::uint index = 0; index < count; ++index) {
            QueueJob(jobs[index]);
        }
    }

    void FreeJob(Job *job) override { delete job; }

    std::mutex m_mutex;
    std::condition_variable m_idle;
    std::size_t m_pending = 0;
};

class Layers final : public JPH::BroadPhaseLayerInterface,
                     public JPH::ObjectVsBroadPhaseLayerFilter,
                     public JPH::ObjectLayerPairFilter {
  public:
    JPH::uint GetNumBroadPhaseLayers() const override { return 2; }

    JPH::BroadPhaseLayer GetBroadPhaseLayer(JPH::ObjectLayer layer) const override {
        return JPH::BroadPhaseLayer(static_cast<JPH::uint8>(layer));
    }

#if defined(JPH_EXTERNAL_PROFILE) || defined(JPH_PROFILE_ENABLED)
    const char *GetBroadPhaseLayerName(JPH::BroadPhaseLayer layer) const override {
        return layer.GetValue() == static_layer ? "Static" : "Moving";
    }
#endif

    bool ShouldCollide(JPH::ObjectLayer object, JPH::BroadPhaseLayer broad_phase) const override {
        return object == moving_layer || broad_phase.GetValue() == moving_layer;
    }

    bool ShouldCollide(JPH::ObjectLayer first, JPH::ObjectLayer second) const override {
        return first == moving_layer || second == moving_layer;
    }
};

struct RawContact {
    JPH::BodyID first;
    JPH::BodyID second;
    bool touching;
};

class Listener final : public JPH::ContactListener {
  public:
    void OnContactAdded(const JPH::Body &first, const JPH::Body &second, const JPH::ContactManifold &,
                        JPH::ContactSettings &) override {
        record({first.GetID(), second.GetID(), true});
    }

    void OnContactRemoved(const JPH::SubShapeIDPair &shapes) override {
        record({shapes.GetBody1ID(), shapes.GetBody2ID(), false});
    }

    std::vector<RawContact> contacts;
    bool allocation_failed = false;

  private:
    void record(RawContact contact) noexcept {
        const std::lock_guard lock(m_mutex);
        try {
            contacts.push_back(contact);
        } catch (const std::bad_alloc &) {
            allocation_failed = true;
        }
    }

    std::mutex m_mutex;
};

JPH::RefConst<JPH::Shape>
makeShape(const std::variant<BoxCollider, SphereCollider, CapsuleCollider, CylinderCollider> &shape) {
    return std::visit(
        []<typename Collider>(const Collider &collider) -> JPH::RefConst<JPH::Shape> {
            if constexpr (std::is_same_v<Collider, BoxCollider>) {
                const auto size = collider.half_extents;
                if (isPositive(size.x) && isPositive(size.y) && isPositive(size.z)) {
                    const float radius = std::min({JPH::cDefaultConvexRadius, size.x, size.y, size.z}) * 0.5F;
                    return new JPH::BoxShape(toJolt(size), radius);
                }
            } else if constexpr (std::is_same_v<Collider, SphereCollider>) {
                if (isPositive(collider.radius)) {
                    return new JPH::SphereShape(collider.radius);
                }
            } else if (isPositive(collider.half_height) && isPositive(collider.radius)) {
                if constexpr (std::is_same_v<Collider, CapsuleCollider>) {
                    return new JPH::CapsuleShape(collider.half_height, collider.radius);
                } else {
                    const float radius =
                        std::min({JPH::cDefaultConvexRadius, collider.half_height, collider.radius}) * 0.5F;
                    return new JPH::CylinderShape(collider.half_height, collider.radius, radius);
                }
            }
            return {};
        },
        shape);
}

} // namespace

namespace detail {

struct Body {
    JPH::BodyInterface *interface = nullptr;
    JPH::BodyID id;
    BodyHandle handle;
    std::uint64_t user_data = 0;

    ~Body() {
        if (!id.IsInvalid()) {
            interface->RemoveBody(id);
            interface->DestroyBody(id);
        }
    }
};

} // namespace detail

struct PhysicsScene::Impl {
    Layers layers;
    JoltJobs jobs;
    JPH::TempAllocatorImplWithMallocFallback temporary{2 * 1024 * 1024};
    Listener listener;
    JPH::PhysicsSystem world;
    SlotMap<std::unique_ptr<detail::Body>> bodies;
    std::vector<ContactEvent> events;

    ~Impl() {
        jobs.drain();
        world.SetContactListener(nullptr);
        bodies.clear();
    }

    const detail::Body *getBody(JPH::BodyID id) const {
        const JPH::BodyLockRead lock(world.GetBodyLockInterface(), id);
        return lock.Succeeded() ? reinterpret_cast<const detail::Body *>(lock.GetBody().GetUserData()) : nullptr;
    }
};

PhysicsScene::PhysicsScene(std::unique_ptr<Impl> impl) : m_impl(std::move(impl)) {}
PhysicsScene::PhysicsScene(PhysicsScene &&) noexcept = default;
PhysicsScene &PhysicsScene::operator=(PhysicsScene &&) noexcept = default;
PhysicsScene::~PhysicsScene() = default;

std::expected<PhysicsScene, Error> PhysicsScene::create(math::Vec3 gravity) {
    if (!isFinite(gravity) || Jobs::isWorkerThread()) {
        return std::unexpected(Error::InvalidArgument);
    }
    try {
        static const JoltRuntime runtime;
        auto impl = std::make_unique<Impl>();
        impl->world.Init(body_capacity, 0, body_capacity * 2, body_capacity * 2, impl->layers, impl->layers,
                         impl->layers);
        impl->world.SetGravity(toJolt(gravity));
        impl->world.SetContactListener(&impl->listener);
        return PhysicsScene(std::move(impl));
    } catch (const std::bad_alloc &) {
        return std::unexpected(Error::AllocationFailed);
    }
}

std::expected<BodyHandle, Error> PhysicsScene::createBody(const BodyDescriptor &descriptor) {
    const auto orientation = descriptor.rotation;
    const float norm = std::hypot(std::hypot(orientation.x, orientation.y), std::hypot(orientation.z, orientation.w));
    if (!m_impl || descriptor.motion > MotionType::Dynamic || !isFinite(descriptor.position) || !isPositive(norm) ||
        !isPositive(descriptor.mass) || !std::isfinite(descriptor.friction) || descriptor.friction < 0.0F ||
        !std::isfinite(descriptor.restitution) || descriptor.restitution < 0.0F || descriptor.restitution > 1.0F ||
        !std::isfinite(descriptor.linear_damping) || descriptor.linear_damping < 0.0F ||
        !std::isfinite(descriptor.gravity_scale)) {
        return std::unexpected(Error::InvalidArgument);
    }
    try {
        const auto shape = makeShape(descriptor.collider);
        if (shape == nullptr) {
            return std::unexpected(Error::InvalidArgument);
        }
        auto body = std::make_unique<detail::Body>();
        body->interface = &m_impl->world.GetBodyInterface();
        body->user_data = descriptor.user_data;
        const JPH::Quat rotation(orientation.x / norm, orientation.y / norm, orientation.z / norm,
                                 orientation.w / norm);
        constexpr JPH::EMotionType motion_types[] = {JPH::EMotionType::Static, JPH::EMotionType::Kinematic,
                                                     JPH::EMotionType::Dynamic};
        const bool is_static = descriptor.motion == MotionType::Static;
        JPH::BodyCreationSettings settings(shape.GetPtr(), toJoltPosition(descriptor.position), rotation,
                                           motion_types[static_cast<std::size_t>(descriptor.motion)],
                                           is_static ? static_layer : moving_layer);
        settings.mUserData = reinterpret_cast<std::uintptr_t>(body.get());
        settings.mFriction = descriptor.friction;
        settings.mRestitution = descriptor.restitution;
        settings.mLinearDamping = descriptor.linear_damping;
        settings.mGravityFactor = descriptor.gravity_scale;
        settings.mAllowSleeping = descriptor.allow_sleep;
        settings.mMotionQuality =
            descriptor.continuous ? JPH::EMotionQuality::LinearCast : JPH::EMotionQuality::Discrete;
        settings.mOverrideMassProperties = JPH::EOverrideMassProperties::CalculateInertia;
        settings.mMassPropertiesOverride.mMass = descriptor.mass;
        body->id = body->interface->CreateAndAddBody(settings, is_static ? JPH::EActivation::DontActivate
                                                                         : JPH::EActivation::Activate);
        if (body->id.IsInvalid()) {
            return std::unexpected(Error::BackendFailure);
        }
        auto handle = m_impl->bodies.emplace(std::move(body));
        if (!handle) {
            return std::unexpected(Error::AllocationFailed);
        }
        (*m_impl->bodies.get(*handle))->handle = *handle;
        return *handle;
    } catch (const std::bad_alloc &) {
        return std::unexpected(Error::AllocationFailed);
    }
}

bool PhysicsScene::destroyBody(BodyHandle body) { return m_impl && m_impl->bodies.erase(body); }

std::optional<BodyState> PhysicsScene::readBody(BodyHandle body) const {
    const auto *entry = m_impl ? m_impl->bodies.get(body) : nullptr;
    if (entry == nullptr) {
        return std::nullopt;
    }
    const auto &record = **entry;
    JPH::RVec3 position;
    JPH::Quat orientation;
    record.interface->GetPositionAndRotation(record.id, position, orientation);
    return BodyState{fromJoltPosition(position),
                     {orientation.GetX(), orientation.GetY(), orientation.GetZ(), orientation.GetW()},
                     fromJolt(record.interface->GetLinearVelocity(record.id)),
                     record.interface->IsActive(record.id)};
}

bool PhysicsScene::setVelocity(BodyHandle body, math::Vec3 velocity) {
    const auto *entry = m_impl ? m_impl->bodies.get(body) : nullptr;
    if (entry == nullptr || !isFinite(velocity) ||
        (*entry)->interface->GetMotionType((*entry)->id) == JPH::EMotionType::Static) {
        return false;
    }
    (*entry)->interface->SetLinearVelocity((*entry)->id, toJolt(velocity));
    return true;
}

bool PhysicsScene::applyImpulse(BodyHandle body, math::Vec3 impulse) {
    const auto *entry = m_impl ? m_impl->bodies.get(body) : nullptr;
    if (entry == nullptr || !isFinite(impulse) ||
        (*entry)->interface->GetMotionType((*entry)->id) != JPH::EMotionType::Dynamic) {
        return false;
    }
    (*entry)->interface->AddImpulse((*entry)->id, toJolt(impulse));
    return true;
}

std::expected<std::span<const ContactEvent>, Error> PhysicsScene::step() {
    if (!m_impl || Jobs::isWorkerThread()) {
        return std::unexpected(Error::InvalidArgument);
    }
    auto &impl = *m_impl;
    impl.events.clear();
    impl.listener.contacts.clear();
    impl.listener.allocation_failed = false;
    const auto result = impl.world.Update(fixed_step, 1, &impl.temporary, &impl.jobs);
    impl.jobs.drain();
    if (result != JPH::EPhysicsUpdateError::None) {
        return std::unexpected(Error::BackendFailure);
    }
    if (impl.listener.allocation_failed) {
        return std::unexpected(Error::AllocationFailed);
    }
    try {
        impl.events.reserve(impl.listener.contacts.size());
        for (const auto &contact : impl.listener.contacts) {
            const auto *first = impl.getBody(contact.first);
            const auto *second = impl.getBody(contact.second);
            if (first == nullptr || second == nullptr) {
                continue;
            }
            if (first->handle.getIndex() > second->handle.getIndex()) {
                std::swap(first, second);
            }
            impl.events.push_back(
                {first->handle, second->handle, first->user_data, second->user_data, contact.touching});
        }
        std::ranges::stable_sort(impl.events, {}, [](const ContactEvent &event) {
            return std::tuple{event.first.getIndex(), event.second.getIndex()};
        });
    } catch (const std::bad_alloc &) {
        return std::unexpected(Error::AllocationFailed);
    }
    return std::span<const ContactEvent>(impl.events);
}

std::optional<RayHit> PhysicsScene::raycast(math::Vec3 origin, math::Vec3 translation, BodyHandle ignore) const {
    if (!m_impl || !isFinite(origin) || !isFinite(translation) || translation == math::Vec3{}) {
        return std::nullopt;
    }
    const auto *entry = m_impl->bodies.get(ignore);
    const JPH::IgnoreSingleBodyFilter filter(entry == nullptr ? JPH::BodyID{} : (*entry)->id);
    const JPH::RRayCast ray(toJoltPosition(origin), toJolt(translation));
    JPH::RayCastResult hit;
    if (!m_impl->world.GetNarrowPhaseQuery().CastRay(ray, hit, {}, {}, filter)) {
        return std::nullopt;
    }
    const JPH::BodyLockRead lock(m_impl->world.GetBodyLockInterface(), hit.mBodyID);
    if (!lock.Succeeded()) {
        return std::nullopt;
    }
    const auto &body = lock.GetBody();
    const auto *record = reinterpret_cast<const detail::Body *>(body.GetUserData());
    const auto point = ray.GetPointOnRay(hit.mFraction);
    return RayHit{record->handle, record->user_data, fromJoltPosition(point),
                  fromJolt(body.GetWorldSpaceSurfaceNormal(hit.mSubShapeID2, point)), hit.mFraction};
}

} // namespace star::physics3d
