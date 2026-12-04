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
}

using BodyHandle = SlotMap<std::unique_ptr<detail::Body>>::Handle;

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

// A closed boundary built from merged tile edges. Contours use body-local coordinates and must
// hold at least four points; the engine closes them, so the first point is not repeated.
struct ChainCollider {
    std::vector<std::vector<math::Vec2>> contours;
};

struct BodyDescriptor {
    MotionType motion = MotionType::Static;
    std::variant<BoxCollider, CircleCollider, ChainCollider> collider;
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
