#include "builtin_components.hpp"

#include "scene/scene.hpp"

#include <array>

namespace star::scene_detail {
namespace {

template <class T> reflect::TypeInfo describe(std::span<const reflect::PropertyInfo> properties) noexcept {
    return {componentTypeId<T>(), ComponentTraits<T>::name,  reflect::TypeKind::Struct, sizeof(T), alignof(T),
            properties,           reflect::makeTypeOps<T>(), reflect::builtin_module,   1,         nullptr};
}

} // namespace

std::span<const reflect::TypeInfo> builtinComponents() noexcept {
    using reflect::makeProperty;
    static const std::array transform{
        makeProperty<Transform, math::Vec3, &Transform::position>("position"),
        makeProperty<Transform, math::Quat, &Transform::rotation>("rotation"),
        makeProperty<Transform, math::Vec3, &Transform::scale>("scale"),
    };
    static const std::array camera{
        makeProperty<Camera, float, &Camera::vertical_fov>("vertical_fov"),
        makeProperty<Camera, float, &Camera::near_plane>("near_plane"),
        makeProperty<Camera, float, &Camera::far_plane>("far_plane"),
    };
    static const std::array mesh{
        makeProperty<MeshRenderer, Guid, &MeshRenderer::mesh>("mesh"),
        makeProperty<MeshRenderer, std::vector<Guid>, &MeshRenderer::materials>("materials"),
        makeProperty<MeshRenderer, bool, &MeshRenderer::cast_shadows>("cast_shadows"),
        makeProperty<MeshRenderer, std::uint32_t, &MeshRenderer::layer_mask>("layer_mask"),
    };
    static const std::array camera_2d{
        makeProperty<Camera2D, float, &Camera2D::orthographic_height>("orthographic_height"),
        makeProperty<Camera2D, float, &Camera2D::near_plane>("near_plane"),
        makeProperty<Camera2D, float, &Camera2D::far_plane>("far_plane"),
    };
    static const std::array pixel_perfect_camera_2d{
        makeProperty<PixelPerfectCamera2D, std::uint32_t, &PixelPerfectCamera2D::reference_width>("reference_width"),
        makeProperty<PixelPerfectCamera2D, std::uint32_t, &PixelPerfectCamera2D::reference_height>("reference_height"),
        makeProperty<PixelPerfectCamera2D, float, &PixelPerfectCamera2D::pixels_per_unit>("pixels_per_unit"),
        makeProperty<PixelPerfectCamera2D, bool, &PixelPerfectCamera2D::integer_scaling>("integer_scaling"),
    };
    static const std::array light{
        makeProperty<Light, bool, &Light::directional>("directional"),
        makeProperty<Light, math::Vec3, &Light::color>("color"),
        makeProperty<Light, float, &Light::intensity>("intensity"),
        makeProperty<Light, float, &Light::range>("range"),
    };
    static constexpr std::array motions{
        reflect::EnumEntry{"Static", std::uint64_t(RigidBodyMotion::Static)},
        reflect::EnumEntry{"Kinematic", std::uint64_t(RigidBodyMotion::Kinematic)},
        reflect::EnumEntry{"Dynamic", std::uint64_t(RigidBodyMotion::Dynamic)},
    };
    static const reflect::TypeInfo motion_type{.id = reflect::makeTypeId("star::RigidBodyMotion"),
                                               .name = "star::RigidBodyMotion",
                                               .kind = reflect::TypeKind::Enum,
                                               .size = sizeof(RigidBodyMotion),
                                               .alignment = alignof(RigidBodyMotion),
                                               .properties = {},
                                               .ops = reflect::makeTypeOps<RigidBodyMotion>(),
                                               .owner = reflect::builtin_module,
                                               .version = 1,
                                               .base = nullptr,
                                               .enum_entries = motions,
                                               .enum_ops = reflect::makeEnumOps<RigidBodyMotion>()};
    static const std::array rigid_body_3d{
        makeProperty<RigidBody3D, RigidBodyMotion, &RigidBody3D::motion>("motion", reflect::PropertyFlags::None,
                                                                         &motion_type),
        makeProperty<RigidBody3D, float, &RigidBody3D::mass>("mass"),
        makeProperty<RigidBody3D, float, &RigidBody3D::friction>("friction"),
        makeProperty<RigidBody3D, float, &RigidBody3D::restitution>("restitution"),
        makeProperty<RigidBody3D, float, &RigidBody3D::linear_damping>("linear_damping"),
        makeProperty<RigidBody3D, float, &RigidBody3D::gravity_scale>("gravity_scale"),
        makeProperty<RigidBody3D, bool, &RigidBody3D::continuous>("continuous"),
        makeProperty<RigidBody3D, bool, &RigidBody3D::allow_sleep>("allow_sleep"),
    };
    static const std::array box_collider_3d{
        makeProperty<BoxCollider3D, math::Vec3, &BoxCollider3D::half_extents>("half_extents"),
    };
    static const std::array sphere_collider_3d{
        makeProperty<SphereCollider3D, float, &SphereCollider3D::radius>("radius"),
    };
    static const std::array capsule_collider_3d{
        makeProperty<CapsuleCollider3D, float, &CapsuleCollider3D::half_height>("half_height"),
        makeProperty<CapsuleCollider3D, float, &CapsuleCollider3D::radius>("radius"),
    };
    static const std::array cylinder_collider_3d{
        makeProperty<CylinderCollider3D, float, &CylinderCollider3D::half_height>("half_height"),
        makeProperty<CylinderCollider3D, float, &CylinderCollider3D::radius>("radius"),
    };
    static const std::array convex_collider_3d{
        makeProperty<ConvexCollider3D, Guid, &ConvexCollider3D::model>("model"),
    };
    static const std::array rigid_body{
        makeProperty<RigidBody2D, RigidBodyMotion, &RigidBody2D::motion>("motion", reflect::PropertyFlags::None,
                                                                         &motion_type),
        makeProperty<RigidBody2D, float, &RigidBody2D::density>("density"),
        makeProperty<RigidBody2D, float, &RigidBody2D::linear_damping>("linear_damping"),
        makeProperty<RigidBody2D, float, &RigidBody2D::gravity_scale>("gravity_scale"),
        makeProperty<RigidBody2D, bool, &RigidBody2D::fixed_rotation>("fixed_rotation"),
        makeProperty<RigidBody2D, bool, &RigidBody2D::continuous>("continuous"),
    };
    static const std::array box_collider{
        makeProperty<BoxCollider2D, math::Vec2, &BoxCollider2D::half_extents>("half_extents"),
        makeProperty<BoxCollider2D, math::Vec2, &BoxCollider2D::offset>("offset"),
        makeProperty<BoxCollider2D, float, &BoxCollider2D::angle>("angle"),
    };
    static const std::array circle_collider{
        makeProperty<CircleCollider2D, float, &CircleCollider2D::radius>("radius"),
        makeProperty<CircleCollider2D, math::Vec2, &CircleCollider2D::offset>("offset"),
    };
    static const std::array sprite_renderer{
        makeProperty<SpriteRenderer2D, Guid, &SpriteRenderer2D::atlas>("atlas"),
        makeProperty<SpriteRenderer2D, std::string, &SpriteRenderer2D::region>("region"),
        makeProperty<SpriteRenderer2D, math::Vec2, &SpriteRenderer2D::size>("size"),
        makeProperty<SpriteRenderer2D, math::Vec3, &SpriteRenderer2D::tint>("tint"),
        makeProperty<SpriteRenderer2D, float, &SpriteRenderer2D::opacity>("opacity"),
        makeProperty<SpriteRenderer2D, float, &SpriteRenderer2D::pixels_per_unit>("pixels_per_unit"),
        makeProperty<SpriteRenderer2D, std::int32_t, &SpriteRenderer2D::layer>("layer"),
        makeProperty<SpriteRenderer2D, std::int32_t, &SpriteRenderer2D::order>("order"),
    };
    static const std::array tilemap_collider{
        makeProperty<TilemapCollider2D, Guid, &TilemapCollider2D::tilemap>("tilemap"),
        makeProperty<TilemapCollider2D, float, &TilemapCollider2D::tile_size>("tile_size"),
        makeProperty<TilemapCollider2D, bool, &TilemapCollider2D::one_way>("one_way"),
    };
    static constexpr std::array audio_buses{
        reflect::EnumEntry{"Master", std::uint64_t(AudioOutputBus::Master)},
        reflect::EnumEntry{"Music", std::uint64_t(AudioOutputBus::Music)},
        reflect::EnumEntry{"Sfx", std::uint64_t(AudioOutputBus::Sfx)},
        reflect::EnumEntry{"Voice", std::uint64_t(AudioOutputBus::Voice)},
        reflect::EnumEntry{"UI", std::uint64_t(AudioOutputBus::UI)},
    };
    static const reflect::TypeInfo audio_bus_type{.id = reflect::makeTypeId("star::AudioOutputBus"),
                                                  .name = "star::AudioOutputBus",
                                                  .kind = reflect::TypeKind::Enum,
                                                  .size = sizeof(AudioOutputBus),
                                                  .alignment = alignof(AudioOutputBus),
                                                  .properties = {},
                                                  .ops = reflect::makeTypeOps<AudioOutputBus>(),
                                                  .owner = reflect::builtin_module,
                                                  .version = 1,
                                                  .base = nullptr,
                                                  .enum_entries = audio_buses,
                                                  .enum_ops = reflect::makeEnumOps<AudioOutputBus>()};
    static const std::array audio_source{
        makeProperty<AudioSource, Guid, &AudioSource::clip>("clip"),
        makeProperty<AudioSource, float, &AudioSource::gain>("gain"),
        makeProperty<AudioSource, float, &AudioSource::pitch>("pitch"),
        makeProperty<AudioSource, float, &AudioSource::min_distance>("min_distance"),
        makeProperty<AudioSource, float, &AudioSource::max_distance>("max_distance"),
        makeProperty<AudioSource, bool, &AudioSource::play_on_start>("play_on_start"),
        makeProperty<AudioSource, bool, &AudioSource::spatial>("spatial"),
        makeProperty<AudioSource, bool, &AudioSource::stream>("stream"),
        makeProperty<AudioSource, bool, &AudioSource::loop>("loop"),
        makeProperty<AudioSource, AudioOutputBus, &AudioSource::bus>("bus", reflect::PropertyFlags::None,
                                                                     &audio_bus_type),
    };
    static const std::array audio_listener{
        makeProperty<AudioListener, bool, &AudioListener::enabled>("enabled"),
    };
    static const std::array types{
        describe<Transform>(transform),
        describe<Camera>(camera),
        describe<Camera2D>(camera_2d),
        describe<PixelPerfectCamera2D>(pixel_perfect_camera_2d),
        describe<MeshRenderer>(mesh),
        describe<Light>(light),
        describe<RigidBody3D>(rigid_body_3d),
        describe<BoxCollider3D>(box_collider_3d),
        describe<SphereCollider3D>(sphere_collider_3d),
        describe<CapsuleCollider3D>(capsule_collider_3d),
        describe<CylinderCollider3D>(cylinder_collider_3d),
        describe<ConvexCollider3D>(convex_collider_3d),
        describe<RigidBody2D>(rigid_body),
        describe<BoxCollider2D>(box_collider),
        describe<CircleCollider2D>(circle_collider),
        describe<SpriteRenderer2D>(sprite_renderer),
        describe<TilemapCollider2D>(tilemap_collider),
        describe<AudioSource>(audio_source),
        describe<AudioListener>(audio_listener),
    };
    return types;
}

} // namespace star::scene_detail

namespace star {

std::span<const reflect::TypeInfo> builtinComponentTypes() noexcept { return scene_detail::builtinComponents(); }

} // namespace star
