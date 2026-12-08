#include "physics/physics_scene_3d.hpp"

#include "jobs/jobs.hpp"

#include <Jolt/Jolt.h>

#include <Jolt/Core/Factory.h>
#include <Jolt/Core/JobSystemWithBarrier.h>
#include <Jolt/Core/TempAllocator.h>
#include <Jolt/Physics/Body/BodyCreationSettings.h>
#include <Jolt/Physics/Body/BodyFilter.h>
#include <Jolt/Physics/Body/BodyLock.h>
#include <Jolt/Physics/Body/BodyLockMulti.h>
#include <Jolt/Physics/Character/CharacterVirtual.h>
#include <Jolt/Physics/Collision/CastResult.h>
#include <Jolt/Physics/Collision/ContactListener.h>
#include <Jolt/Physics/Collision/RayCast.h>
#include <Jolt/Physics/Collision/Shape/BoxShape.h>
#include <Jolt/Physics/Collision/Shape/CapsuleShape.h>
#include <Jolt/Physics/Collision/Shape/ConvexHullShape.h>
#include <Jolt/Physics/Collision/Shape/CylinderShape.h>
#include <Jolt/Physics/Collision/Shape/HeightFieldShape.h>
#include <Jolt/Physics/Collision/Shape/MeshShape.h>
#include <Jolt/Physics/Collision/Shape/RotatedTranslatedShape.h>
#include <Jolt/Physics/Collision/Shape/SphereShape.h>
#include <Jolt/Physics/Collision/Shape/StaticCompoundShape.h>
#include <Jolt/Physics/Constraints/DistanceConstraint.h>
#include <Jolt/Physics/Constraints/FixedConstraint.h>
#include <Jolt/Physics/Constraints/HingeConstraint.h>
#include <Jolt/Physics/PhysicsSystem.h>
#include <Jolt/RegisterTypes.h>

#include <algorithm>
#include <cmath>
#include <condition_variable>
#include <map>
#include <mutex>
#include <new>
#include <tuple>
#include <type_traits>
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
bool isNonNegative(float value) { return std::isfinite(value) && value >= 0.0F; }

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

    [[nodiscard]] auto pair() const { return std::pair{first, second}; }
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
        if (contact.second < contact.first) {
            std::swap(contact.first, contact.second);
        }
        const std::lock_guard lock(m_mutex);
        try {
            contacts.push_back(contact);
        } catch (const std::bad_alloc &) {
            allocation_failed = true;
        }
    }

    std::mutex m_mutex;
};

JPH::RefConst<JPH::Shape> makeHull(const ConvexHullCollider &collider) {
    if (collider.points.size() < 4 || collider.points.size() > 256 || !std::ranges::all_of(collider.points, isFinite)) {
        return {};
    }
    JPH::ConvexHullShapeSettings settings;
    settings.mPoints.reserve(collider.points.size());
    for (const auto point : collider.points) {
        settings.mPoints.push_back(toJolt(point));
    }
    const auto result = settings.Create();
    return result.IsValid() ? JPH::RefConst<JPH::Shape>(result.Get().GetPtr()) : JPH::RefConst<JPH::Shape>{};
}

JPH::RefConst<JPH::Shape> makeCompound(const CompoundConvexCollider &collider) {
    if (collider.parts.empty() || collider.parts.size() > 1024) {
        return {};
    }
    if (collider.parts.size() == 1) {
        return makeHull(collider.parts.front());
    }
    JPH::StaticCompoundShapeSettings settings;
    for (const auto &part : collider.parts) {
        const auto hull = makeHull(part);
        if (hull == nullptr) {
            return {};
        }
        settings.AddShape(JPH::Vec3::sZero(), JPH::Quat::sIdentity(), hull.GetPtr());
    }
    const auto result = settings.Create();
    return result.IsValid() ? JPH::RefConst<JPH::Shape>(result.Get().GetPtr()) : JPH::RefConst<JPH::Shape>{};
}

JPH::RefConst<JPH::Shape> makeMesh(const MeshCollider &collider) {
    if (collider.vertices.size() < 3 || collider.indices.size() < 3 || collider.indices.size() % 3 != 0) {
        return {};
    }
    JPH::VertexList vertices;
    vertices.reserve(collider.vertices.size());
    for (const auto vertex : collider.vertices) {
        if (!isFinite(vertex)) {
            return {};
        }
        vertices.push_back(JPH::Float3{vertex.x, vertex.y, vertex.z});
    }
    JPH::IndexedTriangleList triangles;
    triangles.reserve(collider.indices.size() / 3);
    for (std::size_t index = 0; index < collider.indices.size(); index += 3) {
        const auto first = collider.indices[index];
        const auto second = collider.indices[index + 1];
        const auto third = collider.indices[index + 2];
        if (first >= vertices.size() || second >= vertices.size() || third >= vertices.size()) {
            return {};
        }
        triangles.emplace_back(first, second, third, 0);
    }
    JPH::MeshShapeSettings settings(std::move(vertices), std::move(triangles));
    const auto result = settings.Create();
    return result.IsValid() ? JPH::RefConst<JPH::Shape>(result.Get().GetPtr()) : JPH::RefConst<JPH::Shape>{};
}

JPH::RefConst<JPH::Shape> makeHeightField(const HeightFieldCollider &collider) {
    const auto count = static_cast<std::size_t>(collider.sample_count);
    if (count < 4 || count % 2 != 0 || collider.heights.size() != count * count || !isPositive(collider.spacing.x) ||
        !isPositive(collider.spacing.y) ||
        !std::ranges::all_of(collider.heights, [](float height) { return std::isfinite(height); })) {
        return {};
    }
    const JPH::Vec3 scale{collider.spacing.x, 1.0F, collider.spacing.y};
    const JPH::Vec3 offset{-collider.spacing.x * static_cast<float>(count - 1) * 0.5F, 0.0F,
                           -collider.spacing.y * static_cast<float>(count - 1) * 0.5F};
    JPH::HeightFieldShapeSettings settings(collider.heights.data(), offset, scale, collider.sample_count);
    const auto result = settings.Create();
    return result.IsValid() ? JPH::RefConst<JPH::Shape>(result.Get().GetPtr()) : JPH::RefConst<JPH::Shape>{};
}

JPH::RefConst<JPH::Shape> makeShape(const ColliderShape &shape) {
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
            } else if constexpr (std::is_same_v<Collider, ConvexHullCollider>) {
                return makeHull(collider);
            } else if constexpr (std::is_same_v<Collider, CompoundConvexCollider>) {
                return makeCompound(collider);
            } else if constexpr (std::is_same_v<Collider, MeshCollider>) {
                return makeMesh(collider);
            } else if constexpr (std::is_same_v<Collider, HeightFieldCollider>) {
                return makeHeightField(collider);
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

JPH::Ref<JPH::TwoBodyConstraint> makeJoint(const JointDescriptor &descriptor, JPH::Body &first, JPH::Body &second) {
    return std::visit(
        [&first, &second]<typename Joint>(const Joint &joint) -> JPH::Ref<JPH::TwoBodyConstraint> {
            if constexpr (std::is_same_v<Joint, FixedJoint>) {
                JPH::FixedConstraintSettings settings;
                settings.mAutoDetectPoint = true;
                return settings.Create(first, second);
            } else if constexpr (std::is_same_v<Joint, DistanceJoint>) {
                if (!isFinite(joint.first_anchor) || !isFinite(joint.second_anchor) ||
                    !isNonNegative(joint.min_distance) || !isPositive(joint.max_distance) ||
                    joint.min_distance > joint.max_distance) {
                    return {};
                }
                JPH::DistanceConstraintSettings settings;
                settings.mPoint1 = toJoltPosition(joint.first_anchor);
                settings.mPoint2 = toJoltPosition(joint.second_anchor);
                settings.mMinDistance = joint.min_distance;
                settings.mMaxDistance = joint.max_distance;
                return settings.Create(first, second);
            } else {
                const float axis_length = math::length(joint.axis);
                if (!isFinite(joint.anchor) || !isPositive(axis_length)) {
                    return {};
                }
                JPH::HingeConstraintSettings settings;
                settings.mPoint1 = settings.mPoint2 = toJoltPosition(joint.anchor);
                settings.mHingeAxis1 = settings.mHingeAxis2 = toJolt(joint.axis / axis_length);
                settings.mNormalAxis1 = settings.mNormalAxis2 = settings.mHingeAxis1.GetNormalizedPerpendicular();
                return settings.Create(first, second);
            }
        },
        descriptor.constraint);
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

struct Character {
    JPH::Ref<JPH::CharacterVirtual> controller;
    JPH::CharacterVirtual::ExtendedUpdateSettings movement;
    math::Vec2 requested_velocity;
    float jump_speed = 0.0F;
};

struct Joint {
    JPH::PhysicsSystem *world = nullptr;
    JPH::Ref<JPH::TwoBodyConstraint> constraint;
    BodyHandle first;
    BodyHandle second;

    ~Joint() {
        if (world != nullptr) {
            world->RemoveConstraint(constraint.GetPtr());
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
    SlotMap<std::unique_ptr<detail::Character>> characters;
    SlotMap<std::unique_ptr<detail::Joint>> joints;
    std::vector<ContactEvent> events;
    std::map<std::pair<JPH::BodyID, JPH::BodyID>, std::ptrdiff_t> contact_counts;

    ~Impl() {
        jobs.drain();
        world.SetContactListener(nullptr);
        characters.clear();
        joints.clear();
        bodies.clear();
    }

    const detail::Body *getBody(JPH::BodyID id) const {
        const JPH::BodyLockRead lock(world.GetBodyLockInterface(), id);
        return lock.Succeeded() ? reinterpret_cast<const detail::Body *>(lock.GetBody().GetUserData()) : nullptr;
    }

    void collectContacts() {
        auto &contacts = listener.contacts;
        std::ranges::sort(contacts, {}, &RawContact::pair);
        events.reserve(contacts.size());
        for (auto contact = contacts.begin(); contact != contacts.end();) {
            const auto pair = contact->pair();
            std::ptrdiff_t change = 0;
            do {
                change += contact->touching ? 1 : -1;
                ++contact;
            } while (contact != contacts.end() && contact->pair() == pair);
            auto count = contact_counts.find(pair);
            const auto previous = count == contact_counts.end() ? 0 : count->second;
            const auto current = std::max(std::ptrdiff_t{0}, previous + change);
            if (current == previous) {
                continue;
            }
            const auto *first = getBody(pair.first);
            const auto *second = getBody(pair.second);
            if (first == nullptr || second == nullptr) {
                contact_counts.erase(pair);
                continue;
            }
            if (current == 0) {
                contact_counts.erase(pair);
            } else {
                contact_counts.insert_or_assign(pair, current);
            }
            if ((previous != 0) == (current != 0)) {
                continue;
            }
            if (first->handle.getIndex() > second->handle.getIndex()) {
                std::swap(first, second);
            }
            events.push_back({first->handle, second->handle, first->user_data, second->user_data, current != 0});
        }
        std::ranges::sort(events, {}, [](const ContactEvent &event) {
            return std::tuple{event.first.getIndex(), event.second.getIndex()};
        });
    }

    void moveCharacters(float time_step) {
        const auto gravity = world.GetGravity();
        for (std::size_t index = 0; index < characters.getSize(); ++index) {
            auto &character = **characters.get(characters.getHandleAt(index));
            auto &controller = *character.controller;
            controller.UpdateGroundVelocity();
            const float vertical_speed = controller.GetLinearVelocity().GetY();
            const auto ground_velocity = controller.GetGroundVelocity();
            JPH::Vec3 velocity(character.requested_velocity.x, 0.0F, character.requested_velocity.y);
            const float jump_speed = std::exchange(character.jump_speed, 0.0F);
            if (controller.GetGroundState() == JPH::CharacterBase::EGroundState::OnGround &&
                vertical_speed - ground_velocity.GetY() < 0.1F) {
                velocity += ground_velocity + JPH::Vec3(0.0F, jump_speed, 0.0F);
            } else {
                velocity.SetY(vertical_speed);
            }
            controller.SetLinearVelocity(velocity + gravity * time_step);
            controller.ExtendedUpdate(time_step, gravity, character.movement,
                                      world.GetDefaultBroadPhaseLayerFilter(moving_layer),
                                      world.GetDefaultLayerFilter(moving_layer), {}, {}, temporary);
        }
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

bool PhysicsScene::destroyBody(BodyHandle body) {
    if (!m_impl || !m_impl->bodies.contains(body)) {
        return false;
    }
    for (std::size_t index = m_impl->joints.getSize(); index > 0; --index) {
        const auto handle = m_impl->joints.getHandleAt(index - 1);
        const auto &joint = **m_impl->joints.get(handle);
        if (joint.first == body || joint.second == body) {
            m_impl->joints.erase(handle);
        }
    }
    const auto id = (*m_impl->bodies.get(body))->id;
    std::erase_if(m_impl->contact_counts,
                  [id](const auto &entry) { return entry.first.first == id || entry.first.second == id; });
    return m_impl->bodies.erase(body);
}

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

bool PhysicsScene::setTransform(BodyHandle body, math::Vec3 position, math::Quat rotation) {
    const auto *entry = m_impl ? m_impl->bodies.get(body) : nullptr;
    const float norm = std::hypot(std::hypot(rotation.x, rotation.y), std::hypot(rotation.z, rotation.w));
    if (entry == nullptr || !isFinite(position) || !isPositive(norm)) {
        return false;
    }
    auto &record = **entry;
    const auto activate = record.interface->GetMotionType(record.id) == JPH::EMotionType::Static
                              ? JPH::EActivation::DontActivate
                              : JPH::EActivation::Activate;
    record.interface->SetPositionAndRotation(
        record.id, toJoltPosition(position),
        {rotation.x / norm, rotation.y / norm, rotation.z / norm, rotation.w / norm}, activate);
    return true;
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

std::expected<CharacterHandle, Error> PhysicsScene::createCharacter(const CharacterDescriptor &descriptor) {
    if (!m_impl || !isFinite(descriptor.position) || !isPositive(descriptor.radius) ||
        !isPositive(descriptor.half_height) || !isPositive(descriptor.mass) ||
        !isNonNegative(descriptor.push_strength) || !isPositive(descriptor.max_slope) ||
        descriptor.max_slope >= math::pi * 0.5F || !isNonNegative(descriptor.step_height) ||
        !isNonNegative(descriptor.stick_distance)) {
        return std::unexpected(Error::InvalidArgument);
    }
    try {
        auto character = std::make_unique<detail::Character>();
        const JPH::RefConst<JPH::Shape> capsule = new JPH::CapsuleShape(descriptor.half_height, descriptor.radius);
        const float center_height = descriptor.half_height + descriptor.radius;
        JPH::CharacterVirtualSettings settings;
        settings.mShape = new JPH::RotatedTranslatedShape(JPH::Vec3(0.0F, center_height, 0.0F), JPH::Quat::sIdentity(),
                                                          capsule.GetPtr());
        settings.mSupportingVolume = JPH::Plane(JPH::Vec3::sAxisY(), -descriptor.radius);
        settings.mMaxSlopeAngle = descriptor.max_slope;
        settings.mMass = descriptor.mass;
        settings.mMaxStrength = descriptor.push_strength;
        character->controller = new JPH::CharacterVirtual(&settings, toJoltPosition(descriptor.position),
                                                          JPH::Quat::sIdentity(), &m_impl->world);
        character->movement.mWalkStairsStepUp = JPH::Vec3(0.0F, descriptor.step_height, 0.0F);
        character->movement.mStickToFloorStepDown = JPH::Vec3(0.0F, -descriptor.stick_distance, 0.0F);
        const auto handle = m_impl->characters.emplace(std::move(character));
        if (!handle) {
            return std::unexpected(Error::AllocationFailed);
        }
        return *handle;
    } catch (const std::bad_alloc &) {
        return std::unexpected(Error::AllocationFailed);
    }
}

bool PhysicsScene::destroyCharacter(CharacterHandle character) { return m_impl && m_impl->characters.erase(character); }

std::optional<CharacterState> PhysicsScene::readCharacter(CharacterHandle character) const {
    const auto *entry = m_impl ? m_impl->characters.get(character) : nullptr;
    if (entry == nullptr) {
        return std::nullopt;
    }
    const auto &controller = *(*entry)->controller;
    return CharacterState{fromJoltPosition(controller.GetPosition()), fromJolt(controller.GetLinearVelocity()),
                          controller.GetGroundState() == JPH::CharacterBase::EGroundState::OnGround};
}

bool PhysicsScene::moveCharacter(CharacterHandle character, math::Vec2 velocity, float jump_speed) {
    auto *entry = m_impl ? m_impl->characters.get(character) : nullptr;
    if (entry == nullptr || !std::isfinite(velocity.x) || !std::isfinite(velocity.y) || !isNonNegative(jump_speed)) {
        return false;
    }
    (*entry)->requested_velocity = velocity;
    (*entry)->jump_speed = std::max((*entry)->jump_speed, jump_speed);
    return true;
}

std::expected<JointHandle, Error> PhysicsScene::createJoint(const JointDescriptor &descriptor) {
    if (!m_impl || descriptor.first == descriptor.second) {
        return std::unexpected(Error::InvalidArgument);
    }
    const auto *first = m_impl->bodies.get(descriptor.first);
    const auto *second = m_impl->bodies.get(descriptor.second);
    if (first == nullptr || second == nullptr) {
        return std::unexpected(Error::InvalidArgument);
    }
    try {
        auto joint = std::make_unique<detail::Joint>();
        {
            const JPH::BodyID ids[] = {(*first)->id, (*second)->id};
            const JPH::BodyLockMultiWrite lock(m_impl->world.GetBodyLockInterface(), ids, 2);
            auto *locked_first = lock.GetBody(0);
            auto *locked_second = lock.GetBody(1);
            if (locked_first == nullptr || locked_second == nullptr ||
                (!locked_first->IsDynamic() && !locked_second->IsDynamic())) {
                return std::unexpected(Error::InvalidArgument);
            }
            joint->constraint = makeJoint(descriptor, *locked_first, *locked_second);
        }
        if (joint->constraint == nullptr) {
            return std::unexpected(Error::InvalidArgument);
        }
        joint->first = descriptor.first;
        joint->second = descriptor.second;
        m_impl->world.AddConstraint(joint->constraint.GetPtr());
        joint->world = &m_impl->world;
        const auto handle = m_impl->joints.emplace(std::move(joint));
        if (!handle) {
            return std::unexpected(Error::AllocationFailed);
        }
        return *handle;
    } catch (const std::bad_alloc &) {
        return std::unexpected(Error::AllocationFailed);
    }
}

bool PhysicsScene::destroyJoint(JointHandle joint) { return m_impl && m_impl->joints.erase(joint); }

std::expected<std::span<const ContactEvent>, Error> PhysicsScene::step() { return step(fixed_step); }

std::expected<std::span<const ContactEvent>, Error> PhysicsScene::step(float time_step) {
    if (!m_impl || !isPositive(time_step) || Jobs::isWorkerThread()) {
        return std::unexpected(Error::InvalidArgument);
    }
    auto &impl = *m_impl;
    impl.events.clear();
    impl.listener.contacts.clear();
    impl.listener.allocation_failed = false;
    impl.moveCharacters(time_step);
    const auto result = impl.world.Update(time_step, 1, &impl.temporary, &impl.jobs);
    impl.jobs.drain();
    if (result != JPH::EPhysicsUpdateError::None) {
        return std::unexpected(Error::BackendFailure);
    }
    if (impl.listener.allocation_failed) {
        return std::unexpected(Error::AllocationFailed);
    }
    try {
        impl.collectContacts();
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
