#pragma once

#include "physics/physics_scene_3d.hpp"
#include "scene/scene.hpp"

#include <filesystem>
#include <map>

namespace star::scene_detail {

class ScenePhysics3D {
  public:
    [[nodiscard]] bool setColliderDirectory(const std::filesystem::path &directory) noexcept;
    [[nodiscard]] std::expected<void, SceneError> step(Scene &scene, float time_step) noexcept;
    [[nodiscard]] bool setVelocity(const GameObject &object, math::Vec3 value) noexcept;
    [[nodiscard]] bool applyImpulse(const GameObject &object, math::Vec3 value) noexcept;
    [[nodiscard]] bool moveCharacter(const GameObject &object, math::Vec2 velocity, float jump_speed) noexcept;
    void clear() noexcept;

  private:
    using Collider = std::variant<BoxCollider3D, SphereCollider3D, CapsuleCollider3D, CylinderCollider3D,
                                  ConvexCollider3D, MeshCollider3D, HeightFieldCollider3D>;

    struct Body {
        ObjectHandle object;
        physics3d::BodyHandle handle;
        RigidBody3D settings;
        Collider collider;
        math::Vec3 scale;
        math::Vec3 position;
        math::Quat rotation;
        bool seen = false;
    };

    struct Character {
        ObjectHandle object;
        physics3d::CharacterHandle handle;
        CharacterController3D settings;
        bool seen = false;
    };

    struct Joint {
        ObjectHandle object;
        physics3d::JointHandle handle;
        Guid first;
        Guid second;
        bool seen = false;
    };

    [[nodiscard]] std::expected<void, SceneError> synchronize(const Scene &scene, const GameObject &object,
                                                              const RigidBody3D &settings, const Transform &transform);
    [[nodiscard]] std::expected<physics3d::ColliderShape, SceneError> makeShape(const Collider &collider,
                                                                                math::Vec3 scale);
    [[nodiscard]] std::expected<physics3d::CompoundConvexCollider, SceneError> readConvexModel(Guid model) const;
    [[nodiscard]] std::expected<physics3d::MeshCollider, SceneError> readMeshModel(Guid model) const;
    [[nodiscard]] physics3d::BodyHandle find(const GameObject &object) const noexcept;

    void synchronizeCharacters(Scene &scene);
    void synchronizeJoints(Scene &scene);
    void releaseJointsFor(Guid body);

    std::filesystem::path m_collider_directory;
    std::map<Guid, physics3d::CompoundConvexCollider> m_colliders;
    std::map<Guid, physics3d::MeshCollider> m_meshes;
    std::optional<physics3d::PhysicsScene> m_world;
    std::map<Guid, Body> m_bodies;
    std::map<Guid, Character> m_characters;
    std::map<Guid, Joint> m_joints;
};

} // namespace star::scene_detail
