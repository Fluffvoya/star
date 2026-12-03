#pragma once

#include "core/guid.hpp"
#include "core/math.hpp"
#include "scene/game_object.hpp"

#include <cstdint>
#include <vector>

namespace star {

// A specialization supplies the same qualified name as the registered metadata.
template <class Component> struct ComponentTraits;

struct Transform {
    math::Vec3 position;
    math::Quat rotation;
    math::Vec3 scale{1.0F, 1.0F, 1.0F};
};

struct WorldTransform {
    math::Mat4 matrix = math::Mat4::identity();
};

struct Hierarchy {
    ObjectHandle parent;
    ObjectHandle first_child;
    ObjectHandle last_child;
    ObjectHandle previous_sibling;
    ObjectHandle next_sibling;
    std::uint32_t child_count = 0;
    std::uint32_t depth = 0;
    std::uint32_t sibling_index = 0;
};

struct Camera {
    float vertical_fov = math::pi / 3.0F;
    float near_plane = 0.1F;
    float far_plane = 1000.0F;
};

struct MeshRenderer {
    Guid mesh;
    std::vector<Guid> materials;
    bool cast_shadows = true;
    std::uint32_t layer_mask = 1;
};

struct Light {
    // A directional light follows the object's -Z axis; a point light sits at the object's origin.
    bool directional = false;
    math::Vec3 color{1.0F, 1.0F, 1.0F};
    float intensity = 1.0F;
    float range = 10.0F;
};

enum class RigidBodyMotion : std::uint8_t { Static, Kinematic, Dynamic };

struct RigidBody3D {
    RigidBodyMotion motion = RigidBodyMotion::Static;
    float mass = 1.0F;
    float friction = 0.6F;
    float restitution = 0.0F;
    float linear_damping = 0.05F;
    float gravity_scale = 1.0F;
    bool continuous = false;
    bool allow_sleep = true;
    friend bool operator==(const RigidBody3D &, const RigidBody3D &) = default;
};

struct BoxCollider3D {
    math::Vec3 half_extents{0.5F, 0.5F, 0.5F};
    friend bool operator==(const BoxCollider3D &, const BoxCollider3D &) = default;
};

struct SphereCollider3D {
    float radius = 0.5F;
    friend bool operator==(const SphereCollider3D &, const SphereCollider3D &) = default;
};

struct CapsuleCollider3D {
    float half_height = 0.5F;
    float radius = 0.5F;
    friend bool operator==(const CapsuleCollider3D &, const CapsuleCollider3D &) = default;
};

struct CylinderCollider3D {
    float half_height = 0.5F;
    float radius = 0.5F;
    friend bool operator==(const CylinderCollider3D &, const CylinderCollider3D &) = default;
};

struct ConvexCollider3D {
    // An empty GUID uses the model assigned to MeshRenderer.
    Guid model;
    friend bool operator==(const ConvexCollider3D &, const ConvexCollider3D &) = default;
};

struct RigidBody2D {
    RigidBodyMotion motion = RigidBodyMotion::Static;
    float density = 1.0F;
    float linear_damping = 0.0F;
    float gravity_scale = 1.0F;
    bool fixed_rotation = false;
    bool continuous = false;
    friend bool operator==(const RigidBody2D &, const RigidBody2D &) = default;
};

struct BoxCollider2D {
    math::Vec2 half_extents{0.5F, 0.5F};
    math::Vec2 offset;
    float angle = 0.0F;
    friend bool operator==(const BoxCollider2D &, const BoxCollider2D &) = default;
};

struct CircleCollider2D {
    float radius = 0.5F;
    math::Vec2 offset;
    friend bool operator==(const CircleCollider2D &, const CircleCollider2D &) = default;
};

enum class AudioOutputBus : std::uint8_t { Master, Music, Sfx, Voice, UI };

struct AudioSource {
    Guid clip;
    float gain = 1.0F;
    float pitch = 1.0F;
    float min_distance = 1.0F;
    float max_distance = 100.0F;
    bool play_on_start = false;
    bool spatial = false;
    bool stream = false;
    bool loop = false;
    AudioOutputBus bus = AudioOutputBus::Sfx;
    friend bool operator==(const AudioSource &, const AudioSource &) = default;
};

struct AudioListener {
    bool enabled = true;
};

template <> struct ComponentTraits<Transform> {
    static constexpr auto name = "star::Transform";
};
template <> struct ComponentTraits<Camera> {
    static constexpr auto name = "star::Camera";
};
template <> struct ComponentTraits<MeshRenderer> {
    static constexpr auto name = "star::MeshRenderer";
};
template <> struct ComponentTraits<Light> {
    static constexpr auto name = "star::Light";
};
template <> struct ComponentTraits<RigidBody3D> {
    static constexpr auto name = "star::RigidBody3D";
};
template <> struct ComponentTraits<BoxCollider3D> {
    static constexpr auto name = "star::BoxCollider3D";
};
template <> struct ComponentTraits<SphereCollider3D> {
    static constexpr auto name = "star::SphereCollider3D";
};
template <> struct ComponentTraits<CapsuleCollider3D> {
    static constexpr auto name = "star::CapsuleCollider3D";
};
template <> struct ComponentTraits<CylinderCollider3D> {
    static constexpr auto name = "star::CylinderCollider3D";
};
template <> struct ComponentTraits<ConvexCollider3D> {
    static constexpr auto name = "star::ConvexCollider3D";
};
template <> struct ComponentTraits<RigidBody2D> {
    static constexpr auto name = "star::RigidBody2D";
};
template <> struct ComponentTraits<BoxCollider2D> {
    static constexpr auto name = "star::BoxCollider2D";
};
template <> struct ComponentTraits<CircleCollider2D> {
    static constexpr auto name = "star::CircleCollider2D";
};
template <> struct ComponentTraits<AudioSource> {
    static constexpr auto name = "star::AudioSource";
};
template <> struct ComponentTraits<AudioListener> {
    static constexpr auto name = "star::AudioListener";
};

} // namespace star
