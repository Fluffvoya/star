#pragma once

#include "physics/physics_scene_2d.hpp"
#include "scene/scene.hpp"

#include <filesystem>
#include <map>

namespace star::scene_detail {

class ScenePhysics2D {
  public:
    [[nodiscard]] bool setTilemapDirectory(const std::filesystem::path &directory) noexcept;
    [[nodiscard]] std::expected<void, SceneError> step(Scene &scene, float time_step) noexcept;
    [[nodiscard]] bool setVelocity(const GameObject &object, math::Vec2 value) noexcept;
    [[nodiscard]] bool applyImpulse(const GameObject &object, math::Vec2 value) noexcept;
    [[nodiscard]] bool moveCharacter(const GameObject &object, math::Vec2 velocity, float jump_speed) noexcept;
    void clear() noexcept;

  private:
    using Collider = std::variant<BoxCollider2D, CircleCollider2D, CapsuleCollider2D, PolygonCollider2D, EdgeCollider2D,
                                  TilemapCollider2D>;
    using Contours = std::vector<std::vector<math::Vec2>>;

    struct Body {
        ObjectHandle object;
        physics2d::BodyHandle handle;
        RigidBody2D settings;
        Collider collider;
        math::Vec2 scale;
        math::Vec2 position;
        float angle = 0.0F;
        bool seen = false;
    };

    struct Character {
        ObjectHandle object;
        physics2d::CharacterHandle handle;
        CharacterController2D settings;
        bool seen = false;
    };

    struct Joint {
        ObjectHandle object;
        physics2d::JointHandle handle;
        Guid first;
        Guid second;
        bool seen = false;
    };

    std::expected<void, SceneError> synchronize(const Scene &scene, const GameObject &object,
                                                const RigidBody2D &settings, const Transform &transform);
    [[nodiscard]] std::expected<Contours, SceneError> readTilemapContours(const Scene &scene,
                                                                          const TilemapCollider2D &collider);
    [[nodiscard]] physics2d::BodyHandle find(const GameObject &object) const noexcept;
    void synchronizeCharacters(Scene &scene);
    void synchronizeJoints(Scene &scene);
    void releaseJointsFor(Guid body);

    std::filesystem::path m_tilemap_directory;
    std::map<Guid, Contours> m_contours;
    std::optional<physics2d::PhysicsScene> m_world;
    std::map<Guid, Body> m_bodies;
    std::map<Guid, Character> m_characters;
    std::map<Guid, Joint> m_joints;
};

} // namespace star::scene_detail
