#pragma once

#include "core/guid.hpp"
#include "core/math.hpp"
#include "scene/game_object.hpp"

#include <array>
#include <cstdint>
#include <memory>
#include <span>
#include <string>
#include <utility>
#include <variant>
#include <vector>

namespace star {

struct SceneAnimationAccess;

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

enum class AnimatorStatus : std::uint8_t { Idle, Ready, MissingAsset, InvalidAsset, SamplingFailed };

struct STAR_SCENE_API Animator {
    Animator();
    ~Animator();
    Animator(const Animator &);
    Animator &operator=(const Animator &);
    Animator(Animator &&) noexcept;
    Animator &operator=(Animator &&) noexcept;

    Guid graph;
    Guid skeleton;
    float speed = 1.0F;
    bool preview = false;

    [[nodiscard]] bool setFloat(std::size_t slot, float value) noexcept;
    [[nodiscard]] bool setInteger(std::size_t slot, std::int64_t value) noexcept;
    [[nodiscard]] bool setBool(std::size_t slot, bool value) noexcept;
    [[nodiscard]] bool trigger(std::size_t slot) noexcept;
    [[nodiscard]] AnimatorStatus status() const noexcept { return m_status; }
    [[nodiscard]] std::span<const math::Mat4> pose() const noexcept;
    [[nodiscard]] std::span<const std::string> events() const noexcept;
    [[nodiscard]] math::Vec3 rootMotion() const noexcept;

  private:
    friend struct SceneAnimationAccess;
    struct State;
    using Parameter = std::variant<float, std::int64_t, bool, std::monostate>;
    bool setParameter(std::size_t slot, Parameter value) noexcept;
    std::unique_ptr<State> m_runtime;
    std::vector<std::pair<std::size_t, Parameter>> m_pending;
    AnimatorStatus m_status = AnimatorStatus::Idle;
};

struct SkeletalMeshRenderer {
    Guid mesh;
    bool cast_shadows = true;
    std::uint32_t layer_mask = ~std::uint32_t{0};
};

// Orthographic camera for 2D scenes. The object looks down -Z and the view is centred on its origin.
struct Camera2D {
    // Full vertical extent of the view in world units. A PixelPerfectCamera2D overrides it.
    float orthographic_height = 10.0F;
    float near_plane = -100.0F;
    float far_plane = 100.0F;
    friend bool operator==(const Camera2D &, const Camera2D &) = default;
};

// Magnifies a fixed reference resolution by whole pixels so sprite edges never shimmer.
// Pair it with Camera2D on the same object.
struct PixelPerfectCamera2D {
    std::uint32_t reference_width = 320;
    std::uint32_t reference_height = 180;
    float pixels_per_unit = 16.0F;
    // When false the view fills the window with a fractional magnification.
    bool integer_scaling = true;
    friend bool operator==(const PixelPerfectCamera2D &, const PixelPerfectCamera2D &) = default;
};

// Draws one sprite from an atlas texture. The UV bounds, size and pivot below are the low level
// entry; naming a `.atlas` region makes its rectangle, pivot and pixel size win instead.
struct SpriteRenderer2D {
    // Atlas texture asset. UV bounds select the sprite inside it.
    Guid atlas;
    // Optional region name inside a `.atlas` asset.
    std::string region;
    math::Vec2 uv_min{0.0F, 0.0F};
    math::Vec2 uv_max{1.0F, 1.0F};
    math::Vec2 size{1.0F, 1.0F};
    // Normalized pivot inside the quad. The object origin sits at the pivot.
    math::Vec2 pivot{0.5F, 0.5F};
    std::array<float, 4> tint{1.0F, 1.0F, 1.0F, 1.0F};
    // Converts region pixels to world units when a region supplies the size.
    float pixels_per_unit = 16.0F;
    std::int32_t layer = 0;
    std::int32_t order = 0;
    bool flip_x = false;
    bool flip_y = false;
    // Sorts sprites in the same layer and order by their bottom edge.
    bool sort_by_y = false;
    friend bool operator==(const SpriteRenderer2D &, const SpriteRenderer2D &) = default;
};

struct TilemapRenderer2D {
    // Tilemap asset resolved from the content directory as <guid>.tilemap.
    Guid tilemap;
    // World units per tile.
    float tile_size = 1.0F;
    std::int32_t layer = 0;
    bool sort_by_y = false;
    friend bool operator==(const TilemapRenderer2D &, const TilemapRenderer2D &) = default;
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

struct MeshCollider3D {
    // An empty GUID uses the model assigned to MeshRenderer. Triangle meshes are static-only.
    Guid model;
    friend bool operator==(const MeshCollider3D &, const MeshCollider3D &) = default;
};

struct HeightFieldCollider3D {
    // Square grid of heights sampled on the local XZ plane, row-major, centered on the object origin.
    std::uint32_t sample_count = 0;
    math::Vec2 spacing{1.0F, 1.0F};
    std::vector<float> heights;
    friend bool operator==(const HeightFieldCollider3D &, const HeightFieldCollider3D &) = default;
};

struct CharacterController3D {
    // The object origin is the bottom of the capsule.
    float radius = 0.35F;
    float half_height = 0.55F;
    float mass = 70.0F;
    float push_strength = 100.0F;
    float max_slope_degrees = 50.0F;
    float step_height = 0.4F;
    float stick_distance = 0.5F;
    friend bool operator==(const CharacterController3D &, const CharacterController3D &) = default;
};

// Joint components connect the owning object to connected_body. Anchors use world space at creation.
struct FixedJoint3D {
    Guid connected_body;
    friend bool operator==(const FixedJoint3D &, const FixedJoint3D &) = default;
};

struct HingeJoint3D {
    Guid connected_body;
    math::Vec3 anchor;
    math::Vec3 axis{0.0F, 1.0F, 0.0F};
    friend bool operator==(const HingeJoint3D &, const HingeJoint3D &) = default;
};

struct DistanceJoint3D {
    Guid connected_body;
    math::Vec3 first_anchor;
    math::Vec3 second_anchor;
    float min_distance = 0.0F;
    float max_distance = 1.0F;
    friend bool operator==(const DistanceJoint3D &, const DistanceJoint3D &) = default;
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

// Builds a static chain boundary from the solid tiles of a tile map asset. The map is read from the
// scene tile map directory as `<guid>.tilemap` next to its tileset, and the map's bottom-left corner
// is placed at the object origin. Pair it with a static RigidBody2D.
struct TilemapCollider2D {
    Guid tilemap;
    float tile_size = 1.0F;
    // Contacts only resolve while the other body is above the surface.
    bool one_way = false;
    friend bool operator==(const TilemapCollider2D &, const TilemapCollider2D &) = default;
};

struct CapsuleCollider2D {
    float half_height = 0.5F;
    float radius = 0.25F;
    math::Vec2 offset;
    friend bool operator==(const CapsuleCollider2D &, const CapsuleCollider2D &) = default;
};

struct PolygonCollider2D {
    // Convex outline with three to eight counter-clockwise points.
    std::vector<math::Vec2> points;
    math::Vec2 offset;
    float angle = 0.0F;
    friend bool operator==(const PolygonCollider2D &, const PolygonCollider2D &) = default;
};

struct EdgeCollider2D {
    // Two points make a single edge; four or more make a one-sided chain.
    std::vector<math::Vec2> points;
    bool loop = false;
    friend bool operator==(const EdgeCollider2D &, const EdgeCollider2D &) = default;
};

struct CharacterController2D {
    // The object origin is the bottom center of the capsule.
    float radius = 0.35F;
    float half_height = 0.55F;
    float max_slope_degrees = 50.0F;
    float step_height = 0.2F;
    float stick_distance = 0.2F;
    friend bool operator==(const CharacterController2D &, const CharacterController2D &) = default;
};

// Joint components connect the owning object to connected_body. Anchors use world space at creation.
struct DistanceJoint2D {
    Guid connected_body;
    math::Vec2 first_anchor;
    math::Vec2 second_anchor;
    float min_length = 0.0F;
    float max_length = 1.0F;
    friend bool operator==(const DistanceJoint2D &, const DistanceJoint2D &) = default;
};

struct RevoluteJoint2D {
    Guid connected_body;
    math::Vec2 anchor;
    bool enable_limit = false;
    float lower_angle = 0.0F;
    float upper_angle = 0.0F;
    bool enable_motor = false;
    float motor_speed = 0.0F;
    float max_motor_torque = 0.0F;
    friend bool operator==(const RevoluteJoint2D &, const RevoluteJoint2D &) = default;
};

struct PrismaticJoint2D {
    Guid connected_body;
    math::Vec2 anchor;
    math::Vec2 axis{1.0F, 0.0F};
    bool enable_limit = false;
    float lower_translation = 0.0F;
    float upper_translation = 0.0F;
    bool enable_motor = false;
    float motor_speed = 0.0F;
    float max_motor_force = 0.0F;
    friend bool operator==(const PrismaticJoint2D &, const PrismaticJoint2D &) = default;
};

struct WeldJoint2D {
    Guid connected_body;
    math::Vec2 anchor;
    friend bool operator==(const WeldJoint2D &, const WeldJoint2D &) = default;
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
template <> struct ComponentTraits<Camera2D> {
    static constexpr auto name = "star::Camera2D";
};
template <> struct ComponentTraits<PixelPerfectCamera2D> {
    static constexpr auto name = "star::PixelPerfectCamera2D";
};
template <> struct ComponentTraits<SpriteRenderer2D> {
    static constexpr auto name = "star::SpriteRenderer2D";
};

template <> struct ComponentTraits<Animator> {
    static constexpr auto name = "star::Animator";
};

template <> struct ComponentTraits<SkeletalMeshRenderer> {
    static constexpr auto name = "star::SkeletalMeshRenderer";
};
template <> struct ComponentTraits<TilemapRenderer2D> {
    static constexpr auto name = "star::TilemapRenderer2D";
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
template <> struct ComponentTraits<MeshCollider3D> {
    static constexpr auto name = "star::MeshCollider3D";
};
template <> struct ComponentTraits<HeightFieldCollider3D> {
    static constexpr auto name = "star::HeightFieldCollider3D";
};
template <> struct ComponentTraits<CharacterController3D> {
    static constexpr auto name = "star::CharacterController3D";
};
template <> struct ComponentTraits<FixedJoint3D> {
    static constexpr auto name = "star::FixedJoint3D";
};
template <> struct ComponentTraits<HingeJoint3D> {
    static constexpr auto name = "star::HingeJoint3D";
};
template <> struct ComponentTraits<DistanceJoint3D> {
    static constexpr auto name = "star::DistanceJoint3D";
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
template <> struct ComponentTraits<TilemapCollider2D> {
    static constexpr auto name = "star::TilemapCollider2D";
};
template <> struct ComponentTraits<CapsuleCollider2D> {
    static constexpr auto name = "star::CapsuleCollider2D";
};
template <> struct ComponentTraits<PolygonCollider2D> {
    static constexpr auto name = "star::PolygonCollider2D";
};
template <> struct ComponentTraits<EdgeCollider2D> {
    static constexpr auto name = "star::EdgeCollider2D";
};
template <> struct ComponentTraits<CharacterController2D> {
    static constexpr auto name = "star::CharacterController2D";
};
template <> struct ComponentTraits<DistanceJoint2D> {
    static constexpr auto name = "star::DistanceJoint2D";
};
template <> struct ComponentTraits<RevoluteJoint2D> {
    static constexpr auto name = "star::RevoluteJoint2D";
};
template <> struct ComponentTraits<PrismaticJoint2D> {
    static constexpr auto name = "star::PrismaticJoint2D";
};
template <> struct ComponentTraits<WeldJoint2D> {
    static constexpr auto name = "star::WeldJoint2D";
};
template <> struct ComponentTraits<AudioSource> {
    static constexpr auto name = "star::AudioSource";
};
template <> struct ComponentTraits<AudioListener> {
    static constexpr auto name = "star::AudioListener";
};

} // namespace star
