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

namespace star::physics2d {

namespace detail {
struct Body;
struct Joint;
struct Character;
} // namespace detail

using BodyHandle = SlotMap<std::unique_ptr<detail::Body>>::Handle;
using JointHandle = SlotMap<std::unique_ptr<detail::Joint>>::Handle;
using CharacterHandle = SlotMap<std::unique_ptr<detail::Character>>::Handle;

enum class Error : std::uint8_t { InvalidArgument, AllocationFailed, BackendFailure };
enum class MotionType : std::uint8_t { Static, Kinematic, Dynamic };

struct BoxCollider {
    math::Vec2 half_extents{0.5F, 0.5F};
    math::Vec2 offset;
    float angle = 0.0F;
};

struct CircleCollider {
    float radius = 0.5F;
    math::Vec2 offset;
};

struct CapsuleCollider {
    // The capsule axis is vertical; half_height is the half distance between the cap centers.
    float half_height = 0.5F;
    float radius = 0.25F;
    math::Vec2 offset;
};

struct PolygonCollider {
    // Convex hull with three to eight counter-clockwise points. Concave input is rejected.
    std::vector<math::Vec2> points;
    math::Vec2 offset;
    float angle = 0.0F;
};

struct ChainCollider {
    // A one-sided chain of segments. Looped chains close the last point back to the first.
    std::vector<math::Vec2> points;
    bool loop = false;
};

// A closed boundary built from merged tile edges. Contours use body-local coordinates and must
// hold at least four points; the engine closes them, so the first point is not repeated.
struct ContourCollider {
    std::vector<std::vector<math::Vec2>> contours;
};

using ColliderShape =
    std::variant<BoxCollider, CircleCollider, CapsuleCollider, PolygonCollider, ChainCollider, ContourCollider>;

struct BodyDescriptor {
    MotionType motion = MotionType::Static;
    ColliderShape collider;
    math::Vec2 position;
    float angle = 0.0F;
    float density = 1.0F;
    float friction = 0.6F;
    float restitution = 0.0F;
    float linear_damping = 0.0F;
    float gravity_scale = 1.0F;
    bool fixed_rotation = false;
    bool continuous = false;
    // Contacts only resolve while the other body is above this one.
    bool one_way = false;
    std::uint32_t category_bits = 1;
    std::uint32_t collision_mask = UINT32_MAX;
    std::uint64_t user_data = 0;
};

struct BodyState {
    math::Vec2 position;
    float angle = 0.0F;
    math::Vec2 velocity;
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
    math::Vec2 point;
    math::Vec2 normal;
    float fraction = 0.0F;
};

struct DistanceJoint {
    // Anchors are world space points at creation time.
    math::Vec2 first_anchor;
    math::Vec2 second_anchor;
    float min_length = 0.0F;
    float max_length = 1.0F;
    bool enable_spring = false;
    float hertz = 2.0F;
    float damping_ratio = 1.0F;
};

struct RevoluteJoint {
    math::Vec2 anchor;
    bool enable_limit = false;
    float lower_angle = 0.0F;
    float upper_angle = 0.0F;
    bool enable_motor = false;
    float motor_speed = 0.0F;
    float max_motor_torque = 0.0F;
};

struct PrismaticJoint {
    math::Vec2 anchor;
    math::Vec2 axis{1.0F, 0.0F};
    bool enable_limit = false;
    float lower_translation = 0.0F;
    float upper_translation = 0.0F;
    bool enable_motor = false;
    float motor_speed = 0.0F;
    float max_motor_force = 0.0F;
};

struct WeldJoint {
    math::Vec2 anchor;
    float linear_hertz = 0.0F;
    float angular_hertz = 0.0F;
};

using JointConstraint = std::variant<DistanceJoint, RevoluteJoint, PrismaticJoint, WeldJoint>;

struct JointDescriptor {
    BodyHandle first;
    BodyHandle second;
    JointConstraint constraint;
};

struct CharacterDescriptor {
    // The character position is the bottom center of its capsule.
    math::Vec2 position;
    float radius = 0.35F;
    float half_height = 0.55F;
    float max_slope = 50.0F * math::pi / 180.0F;
    float step_height = 0.2F;
    float stick_distance = 0.2F;
    float gravity_scale = 1.0F;
};

struct CharacterState {
    math::Vec2 position;
    math::Vec2 velocity;
    bool grounded = false;
};

class STAR_PHYSICS_API PhysicsScene final {
  public:
    static constexpr float fixed_step = 1.0F / 60.0F;

    // Call from the scene owner thread. Internal jobs finish before step() returns.
    [[nodiscard]] static std::expected<PhysicsScene, Error> create(math::Vec2 gravity = {0.0F, -9.81F});
    PhysicsScene(PhysicsScene &&) noexcept;
    PhysicsScene &operator=(PhysicsScene &&) noexcept;
    ~PhysicsScene();

    [[nodiscard]] std::expected<BodyHandle, Error> createBody(const BodyDescriptor &descriptor);
    [[nodiscard]] bool destroyBody(BodyHandle body);
    [[nodiscard]] std::optional<BodyState> readBody(BodyHandle body) const;
    [[nodiscard]] bool setVelocity(BodyHandle body, math::Vec2 velocity);
    [[nodiscard]] bool setTransform(BodyHandle body, math::Vec2 position, float angle);
    [[nodiscard]] bool applyImpulse(BodyHandle body, math::Vec2 impulse);

    [[nodiscard]] std::expected<JointHandle, Error> createJoint(const JointDescriptor &descriptor);
    [[nodiscard]] bool destroyJoint(JointHandle joint);

    [[nodiscard]] std::expected<CharacterHandle, Error> createCharacter(const CharacterDescriptor &descriptor);
    [[nodiscard]] bool destroyCharacter(CharacterHandle character);
    [[nodiscard]] std::optional<CharacterState> readCharacter(CharacterHandle character) const;
    // Horizontal velocity uses X and Y. A positive jump speed is consumed on the next step while grounded.
    [[nodiscard]] bool moveCharacter(CharacterHandle character, math::Vec2 velocity, float jump_speed = 0.0F);

    // Events are borrowed until the next step or destruction of the scene.
    [[nodiscard]] std::span<const ContactEvent> step();
    [[nodiscard]] std::span<const ContactEvent> step(float time_step);
    [[nodiscard]] std::optional<RayHit> raycast(math::Vec2 origin, math::Vec2 translation,
                                                std::uint32_t layer_mask = UINT32_MAX, BodyHandle ignore = {}) const;

  private:
    struct Impl;
    explicit PhysicsScene(std::unique_ptr<Impl> impl);

    std::unique_ptr<Impl> m_impl;
};

} // namespace star::physics2d
