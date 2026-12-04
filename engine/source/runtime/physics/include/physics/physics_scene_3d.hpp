#pragma once

#include "core/math.hpp"
#include "core/slot_map.hpp"
#include "physics/export.hpp"

#include <cstdint>
#include <expected>
#include <memory>
#include <optional>
#include <span>
#include <variant>
#include <vector>

namespace star::physics3d {

namespace detail {
struct Body;
struct Character;
struct Joint;
} // namespace detail

using BodyHandle = SlotMap<std::unique_ptr<detail::Body>>::Handle;
using CharacterHandle = SlotMap<std::unique_ptr<detail::Character>>::Handle;
using JointHandle = SlotMap<std::unique_ptr<detail::Joint>>::Handle;

enum class Error : std::uint8_t { InvalidArgument, AllocationFailed, BackendFailure };
enum class MotionType : std::uint8_t { Static, Kinematic, Dynamic };

struct BoxCollider {
    math::Vec3 half_extents{0.5F, 0.5F, 0.5F};
};

struct SphereCollider {
    float radius = 0.5F;
};

struct CapsuleCollider {
    float half_height = 0.5F;
    float radius = 0.5F;
};

struct CylinderCollider {
    float half_height = 0.5F;
    float radius = 0.5F;
};

struct ConvexHullCollider {
    std::vector<math::Vec3> points;
};

struct CompoundConvexCollider {
    // Points in every part share the same body-local coordinate system.
    std::vector<ConvexHullCollider> parts;
};

struct MeshCollider {
    // Static triangle mesh. Indices reference vertices three at a time.
    std::vector<math::Vec3> vertices;
    std::vector<std::uint32_t> indices;
};

struct HeightFieldCollider {
    // Square grid of heights on the local XZ plane, centered on the body origin.
    std::uint32_t sample_count = 0;
    math::Vec2 spacing{1.0F, 1.0F};
    std::vector<float> heights;
};

using ColliderShape = std::variant<BoxCollider, SphereCollider, CapsuleCollider, CylinderCollider, ConvexHullCollider,
                                   CompoundConvexCollider, MeshCollider, HeightFieldCollider>;

struct BodyDescriptor {
    MotionType motion = MotionType::Static;
    ColliderShape collider;
    math::Vec3 position;
    math::Quat rotation;
    float mass = 1.0F;
    float friction = 0.6F;
    float restitution = 0.0F;
    float linear_damping = 0.05F;
    float gravity_scale = 1.0F;
    bool continuous = false;
    bool allow_sleep = true;
    std::uint64_t user_data = 0;
};

struct BodyState {
    math::Vec3 position;
    math::Quat rotation;
    math::Vec3 velocity;
    bool awake = false;
};

struct ContactEvent {
    BodyHandle first;
    BodyHandle second;
    std::uint64_t first_user_data = 0;
    std::uint64_t second_user_data = 0;
    bool touching = false;
};

struct RayHit {
    BodyHandle body;
    std::uint64_t user_data = 0;
    math::Vec3 point;
    math::Vec3 normal;
    float fraction = 0.0F;
};

struct CharacterDescriptor {
    // The character position is the bottom of its capsule in a Y-up world.
    math::Vec3 position;
    float radius = 0.35F;
    float half_height = 0.55F;
    float mass = 70.0F;
    float push_strength = 100.0F;
    float max_slope = 50.0F * math::pi / 180.0F;
    float step_height = 0.4F;
    float stick_distance = 0.5F;
};

struct CharacterState {
    math::Vec3 position;
    math::Vec3 velocity;
    bool grounded = false;
};

struct FixedJoint {};

struct DistanceJoint {
    math::Vec3 first_anchor;
    math::Vec3 second_anchor;
    float min_distance = 0.0F;
    float max_distance = 1.0F;
};

struct HingeJoint {
    math::Vec3 anchor;
    math::Vec3 axis{0.0F, 1.0F, 0.0F};
};

struct JointDescriptor {
    BodyHandle first;
    BodyHandle second;
    // Anchors and axes use world space at creation.
    std::variant<FixedJoint, DistanceJoint, HingeJoint> constraint;
};

class STAR_PHYSICS_API PhysicsScene final {
  public:
    static constexpr float fixed_step = 1.0F / 60.0F;

    // Call from the scene owner thread. Internal jobs finish before step() returns.
    [[nodiscard]] static std::expected<PhysicsScene, Error> create(math::Vec3 gravity = {0.0F, -9.81F, 0.0F});
    PhysicsScene(PhysicsScene &&) noexcept;
    PhysicsScene &operator=(PhysicsScene &&) noexcept;
    ~PhysicsScene();

    [[nodiscard]] std::expected<BodyHandle, Error> createBody(const BodyDescriptor &descriptor);
    [[nodiscard]] bool destroyBody(BodyHandle body);
    [[nodiscard]] std::optional<BodyState> readBody(BodyHandle body) const;
    [[nodiscard]] bool setTransform(BodyHandle body, math::Vec3 position, math::Quat rotation);
    [[nodiscard]] bool setVelocity(BodyHandle body, math::Vec3 velocity);
    [[nodiscard]] bool applyImpulse(BodyHandle body, math::Vec3 impulse);

    [[nodiscard]] std::expected<CharacterHandle, Error> createCharacter(const CharacterDescriptor &descriptor);
    [[nodiscard]] bool destroyCharacter(CharacterHandle character);
    [[nodiscard]] std::optional<CharacterState> readCharacter(CharacterHandle character) const;
    // Horizontal velocity uses X and Z. A positive jump speed is consumed on the next step.
    [[nodiscard]] bool moveCharacter(CharacterHandle character, math::Vec2 velocity, float jump_speed = 0.0F);

    [[nodiscard]] std::expected<JointHandle, Error> createJoint(const JointDescriptor &descriptor);
    [[nodiscard]] bool destroyJoint(JointHandle joint);

    // Events are borrowed until the next step or destruction of the scene.
    [[nodiscard]] std::expected<std::span<const ContactEvent>, Error> step();
    [[nodiscard]] std::expected<std::span<const ContactEvent>, Error> step(float time_step);
    [[nodiscard]] std::optional<RayHit> raycast(math::Vec3 origin, math::Vec3 translation,
                                                BodyHandle ignore = {}) const;

  private:
    struct Impl;
    explicit PhysicsScene(std::unique_ptr<Impl> impl);

    std::unique_ptr<Impl> m_impl;
};

} // namespace star::physics3d
