#include "scene_physics_2d.hpp"

#include "platform/mapped_file.hpp"
#include "renderer/tile_map.hpp"
#include "serialization/archive.hpp"

#include <algorithm>
#include <cmath>
#include <utility>

namespace star::scene_detail {
namespace {

float angle2D(math::Quat rotation) {
    return std::atan2(2.0F * rotation.w * rotation.z, 1.0F - 2.0F * rotation.z * rotation.z);
}

SceneError sceneError(physics2d::Error error) {
    return error == physics2d::Error::InvalidArgument ? SceneError::InvalidComponent : SceneError::ResourceExhausted;
}

math::Vec2 scaled(math::Vec2 point, math::Vec2 scale) { return {point.x * scale.x, point.y * scale.y}; }

} // namespace

bool ScenePhysics2D::setTilemapDirectory(const std::filesystem::path &directory) noexcept {
    if (directory.empty()) {
        return false;
    }
    m_tilemap_directory = directory;
    return true;
}

std::expected<ScenePhysics2D::Contours, SceneError>
ScenePhysics2D::readTilemapContours(const TilemapCollider2D &collider) {
    if (!collider.tilemap.isValid() || m_tilemap_directory.empty()) {
        return std::unexpected(SceneError::InvalidComponent);
    }
    if (const auto cached = m_contours.find(collider.tilemap); cached != m_contours.end()) {
        return cached->second;
    }
    const auto map_file = MappedFile::open(m_tilemap_directory / (collider.tilemap.toString() + ".tilemap"));
    if (!map_file) {
        return std::unexpected(SceneError::InvalidComponent);
    }
    const auto map_bytes = map_file->getBytes();
    const auto map_document =
        serialization::readYaml({reinterpret_cast<const char *>(map_bytes.data()), map_bytes.size()});
    if (!map_document) {
        return std::unexpected(SceneError::InvalidComponent);
    }
    const auto map = readTilemap(*map_document);
    if (!map) {
        return std::unexpected(SceneError::InvalidComponent);
    }
    // The tile map references its tileset by file name in the same directory.
    const auto tileset_file = MappedFile::open(m_tilemap_directory / map->tileset);
    if (!tileset_file) {
        return std::unexpected(SceneError::InvalidComponent);
    }
    const auto tileset_bytes = tileset_file->getBytes();
    const auto tileset_document =
        serialization::readYaml({reinterpret_cast<const char *>(tileset_bytes.data()), tileset_bytes.size()});
    if (!tileset_document) {
        return std::unexpected(SceneError::InvalidComponent);
    }
    const auto tileset = readTileset(*tileset_document);
    if (!tileset) {
        return std::unexpected(SceneError::InvalidComponent);
    }
    // Contours are cached in tile units so one map can serve components with different tile sizes.
    auto contours = renderer::solidTileContours(*map, *tileset);
    if (!contours || contours->empty()) {
        return std::unexpected(SceneError::InvalidComponent);
    }
    return m_contours.try_emplace(collider.tilemap, std::move(*contours)).first->second;
}

std::expected<void, SceneError> ScenePhysics2D::synchronize(const Scene &scene, const GameObject &object,
                                                            const RigidBody2D &settings, const Transform &transform) {
    const auto handle = object.getHandle();
    std::optional<Collider> collider;
    std::size_t shape_count = 0;
    const auto find_shape = [&]<class Shape>() {
        if (const auto *shape = scene.findComponent<Shape>(handle)) {
            collider = *shape;
            ++shape_count;
        }
    };
    find_shape.operator()<BoxCollider2D>();
    find_shape.operator()<CircleCollider2D>();
    find_shape.operator()<CapsuleCollider2D>();
    find_shape.operator()<PolygonCollider2D>();
    find_shape.operator()<EdgeCollider2D>();
    find_shape.operator()<TilemapCollider2D>();
    if (!collider) {
        return {};
    }
    if (shape_count != 1 || settings.motion > RigidBodyMotion::Dynamic || object.getParent() != nullptr ||
        std::abs(transform.rotation.x) > 0.00001F || std::abs(transform.rotation.y) > 0.00001F ||
        scene.findComponent<RigidBody3D>(handle) != nullptr) {
        return std::unexpected(SceneError::InvalidComponent);
    }
    const auto *tilemap = scene.findComponent<TilemapCollider2D>(handle);
    if (tilemap != nullptr && settings.motion != RigidBodyMotion::Static) {
        return std::unexpected(SceneError::InvalidComponent);
    }
    const auto &guid = object.getGuid();
    const math::Vec2 scale{transform.scale.x, transform.scale.y};
    const math::Vec2 position{transform.position.x, transform.position.y};
    const float angle = angle2D(transform.rotation);
    auto entry = m_bodies.find(guid);
    if (entry != m_bodies.end()) {
        auto &body = entry->second;
        if (body.object == handle && body.settings == settings && body.collider == *collider && body.scale == scale) {
            if ((body.position != position || body.angle != angle) &&
                !m_world->setTransform(body.handle, position, angle)) {
                return std::unexpected(SceneError::InvalidComponent);
            }
            body.position = position;
            body.angle = angle;
            body.seen = true;
            return {};
        }
    }
    if (!m_world) {
        auto world = physics2d::PhysicsScene::create();
        if (!world) {
            return std::unexpected(sceneError(world.error()));
        }
        m_world.emplace(std::move(*world));
    }
    physics2d::BodyDescriptor descriptor;
    constexpr physics2d::MotionType motions[]{physics2d::MotionType::Static, physics2d::MotionType::Kinematic,
                                              physics2d::MotionType::Dynamic};
    descriptor.motion = motions[static_cast<std::size_t>(settings.motion)];
    descriptor.position = position;
    descriptor.angle = angle;
    descriptor.density = settings.density;
    descriptor.linear_damping = settings.linear_damping;
    descriptor.gravity_scale = settings.gravity_scale;
    descriptor.fixed_rotation = settings.fixed_rotation;
    descriptor.continuous = settings.continuous;
    const math::Vec2 absolute{std::abs(scale.x), std::abs(scale.y)};
    const float radial = std::max(absolute.x, absolute.y);
    std::expected<void, SceneError> status;
    std::visit(
        [&](const auto &shape) {
            using Shape = std::remove_cvref_t<decltype(shape)>;
            if constexpr (std::same_as<Shape, BoxCollider2D>) {
                descriptor.collider =
                    physics2d::BoxCollider{{shape.half_extents.x * absolute.x, shape.half_extents.y * absolute.y},
                                           scaled(shape.offset, scale),
                                           shape.angle};
            } else if constexpr (std::same_as<Shape, CircleCollider2D>) {
                descriptor.collider = physics2d::CircleCollider{shape.radius * radial, scaled(shape.offset, scale)};
            } else if constexpr (std::same_as<Shape, CapsuleCollider2D>) {
                descriptor.collider = physics2d::CapsuleCollider{shape.half_height * absolute.y, shape.radius * radial,
                                                                 scaled(shape.offset, scale)};
            } else if constexpr (std::same_as<Shape, PolygonCollider2D>) {
                physics2d::PolygonCollider polygon;
                polygon.points.reserve(shape.points.size());
                for (const auto &point : shape.points) {
                    polygon.points.push_back(scaled(point, absolute));
                }
                polygon.offset = scaled(shape.offset, scale);
                polygon.angle = shape.angle;
                descriptor.collider = std::move(polygon);
            } else if constexpr (std::same_as<Shape, TilemapCollider2D>) {
                auto contours = readTilemapContours(shape);
                if (!contours) {
                    status = std::unexpected(contours.error());
                    return;
                }
                // Contours are cached in tile units; the component tile size and the transform scale apply here.
                auto scaled_contours = std::move(*contours);
                for (auto &contour : scaled_contours) {
                    for (auto &point : contour) {
                        point = {point.x * shape.tile_size * scale.x, point.y * shape.tile_size * scale.y};
                    }
                }
                descriptor.collider = physics2d::ContourCollider{std::move(scaled_contours)};
                descriptor.one_way = shape.one_way;
            } else {
                physics2d::ChainCollider chain;
                chain.points.reserve(shape.points.size());
                for (const auto &point : shape.points) {
                    chain.points.push_back(scaled(point, scale));
                }
                chain.loop = shape.loop;
                descriptor.collider = std::move(chain);
            }
        },
        *collider);
    if (!status) {
        return std::unexpected(status.error());
    }
    const auto [slot, inserted] = m_bodies.try_emplace(guid);
    const auto created = m_world->createBody(descriptor);
    if (!created) {
        if (inserted) {
            m_bodies.erase(slot);
        }
        return std::unexpected(sceneError(created.error()));
    }
    if (!inserted) {
        if (slot->second.object == handle && settings.motion != RigidBodyMotion::Static) {
            if (const auto previous = m_world->readBody(slot->second.handle)) {
                static_cast<void>(m_world->setVelocity(*created, previous->velocity));
            }
        }
        releaseJointsFor(guid);
        static_cast<void>(m_world->destroyBody(slot->second.handle));
    }
    slot->second = {handle, *created, settings, *collider, scale, position, angle, true};
    return {};
}

void ScenePhysics2D::synchronizeCharacters(Scene &scene) {
    for (auto &[guid, character] : m_characters) {
        static_cast<void>(guid);
        character.seen = false;
    }
    std::expected<void, SceneError> status;
    for (const auto handle : scene.getObjects()) {
        if (!status) {
            return;
        }
        const auto *object = std::as_const(scene).findObject(handle);
        const auto *settings = scene.findComponent<CharacterController2D>(handle);
        const auto *transform = scene.findComponent<Transform>(handle);
        if (object == nullptr || settings == nullptr || transform == nullptr || !object->isActiveInHierarchy() ||
            object->isPendingDestroy()) {
            continue;
        }
        const auto &guid = object->getGuid();
        auto entry = m_characters.find(guid);
        if (entry != m_characters.end() && entry->second.object == handle && entry->second.settings == *settings) {
            entry->second.seen = true;
            continue;
        }
        if (!m_world) {
            auto world = physics2d::PhysicsScene::create();
            if (!world) {
                status = std::unexpected(sceneError(world.error()));
                return;
            }
            m_world.emplace(std::move(*world));
        }
        physics2d::CharacterDescriptor descriptor;
        descriptor.position = {transform->position.x, transform->position.y};
        descriptor.radius = settings->radius;
        descriptor.half_height = settings->half_height;
        descriptor.max_slope = settings->max_slope_degrees * math::pi / 180.0F;
        descriptor.step_height = settings->step_height;
        descriptor.stick_distance = settings->stick_distance;
        auto created = m_world->createCharacter(descriptor);
        if (!created) {
            status = std::unexpected(sceneError(created.error()));
            return;
        }
        if (entry != m_characters.end()) {
            static_cast<void>(m_world->destroyCharacter(entry->second.handle));
            entry->second = {handle, *created, *settings, true};
        } else {
            m_characters.emplace(guid, Character{handle, *created, *settings, true});
        }
    }
    for (auto entry = m_characters.begin(); entry != m_characters.end();) {
        if (entry->second.seen) {
            ++entry;
            continue;
        }
        static_cast<void>(m_world->destroyCharacter(entry->second.handle));
        entry = m_characters.erase(entry);
    }
}

void ScenePhysics2D::synchronizeJoints(Scene &scene) {
    for (auto &[guid, joint] : m_joints) {
        static_cast<void>(guid);
        joint.seen = false;
    }
    if (!m_world) {
        return;
    }
    const auto ensure = [&](const GameObject &object, Guid other_guid, const auto &constraint) {
        const auto &guid = object.getGuid();
        auto other = m_bodies.find(other_guid);
        auto self = m_bodies.find(guid);
        if (other == m_bodies.end() || self == m_bodies.end() || other_guid == guid) {
            return;
        }
        auto entry = m_joints.find(guid);
        if (entry != m_joints.end() && entry->second.object == object.getHandle() && entry->second.first == guid &&
            entry->second.second == other_guid) {
            entry->second.seen = true;
            return;
        }
        const physics2d::JointDescriptor descriptor{self->second.handle, other->second.handle, constraint};
        auto created = m_world->createJoint(descriptor);
        if (!created) {
            return;
        }
        if (entry != m_joints.end()) {
            static_cast<void>(m_world->destroyJoint(entry->second.handle));
            entry->second = {object.getHandle(), *created, guid, other_guid, true};
        } else {
            m_joints.emplace(guid, Joint{object.getHandle(), *created, guid, other_guid, true});
        }
    };
    for (const auto handle : scene.getObjects()) {
        const auto *object = std::as_const(scene).findObject(handle);
        if (object == nullptr || !object->isActiveInHierarchy() || object->isPendingDestroy()) {
            continue;
        }
        if (const auto *joint = scene.findComponent<DistanceJoint2D>(handle)) {
            ensure(*object, joint->connected_body,
                   physics2d::DistanceJoint{joint->first_anchor, joint->second_anchor, joint->min_length,
                                            joint->max_length});
        }
        if (const auto *joint = scene.findComponent<RevoluteJoint2D>(handle)) {
            physics2d::RevoluteJoint constraint;
            constraint.anchor = joint->anchor;
            constraint.enable_limit = joint->enable_limit;
            constraint.lower_angle = joint->lower_angle;
            constraint.upper_angle = joint->upper_angle;
            constraint.enable_motor = joint->enable_motor;
            constraint.motor_speed = joint->motor_speed;
            constraint.max_motor_torque = joint->max_motor_torque;
            ensure(*object, joint->connected_body, constraint);
        }
        if (const auto *joint = scene.findComponent<PrismaticJoint2D>(handle)) {
            physics2d::PrismaticJoint constraint;
            constraint.anchor = joint->anchor;
            constraint.axis = joint->axis;
            constraint.enable_limit = joint->enable_limit;
            constraint.lower_translation = joint->lower_translation;
            constraint.upper_translation = joint->upper_translation;
            constraint.enable_motor = joint->enable_motor;
            constraint.motor_speed = joint->motor_speed;
            constraint.max_motor_force = joint->max_motor_force;
            ensure(*object, joint->connected_body, constraint);
        }
        if (const auto *joint = scene.findComponent<WeldJoint2D>(handle)) {
            ensure(*object, joint->connected_body, physics2d::WeldJoint{joint->anchor});
        }
    }
    for (auto entry = m_joints.begin(); entry != m_joints.end();) {
        if (entry->second.seen) {
            ++entry;
            continue;
        }
        static_cast<void>(m_world->destroyJoint(entry->second.handle));
        entry = m_joints.erase(entry);
    }
}

void ScenePhysics2D::releaseJointsFor(Guid body) {
    for (auto entry = m_joints.begin(); entry != m_joints.end();) {
        if (entry->second.first == body || entry->second.second == body) {
            static_cast<void>(m_world->destroyJoint(entry->second.handle));
            entry = m_joints.erase(entry);
        } else {
            ++entry;
        }
    }
}

std::expected<void, SceneError> ScenePhysics2D::step(Scene &scene, float time_step) noexcept {
    for (auto &[guid, body] : m_bodies) {
        static_cast<void>(guid);
        body.seen = false;
    }
    std::expected<void, SceneError> status;
    const auto visited = scene.each<const RigidBody2D, const Transform>(
        [&](ObjectHandle handle, const RigidBody2D &settings, const Transform &transform) noexcept {
            const auto *object = std::as_const(scene).findObject(handle);
            if (!status || object == nullptr || !object->isActiveInHierarchy() || object->isPendingDestroy()) {
                return;
            }
            try {
                status = synchronize(scene, *object, settings, transform);
            } catch (...) {
                status = std::unexpected(SceneError::ResourceExhausted);
            }
        });
    if (!visited || !status) {
        return !visited ? visited : status;
    }
    try {
        synchronizeCharacters(scene);
        synchronizeJoints(scene);
    } catch (...) {
        return std::unexpected(SceneError::ResourceExhausted);
    }
    if (!m_world) {
        return {};
    }
    for (auto entry = m_bodies.begin(); entry != m_bodies.end();) {
        if (entry->second.seen) {
            ++entry;
            continue;
        }
        releaseJointsFor(entry->first);
        static_cast<void>(m_world->destroyBody(entry->second.handle));
        entry = m_bodies.erase(entry);
    }
    try {
        static_cast<void>(m_world->step(time_step));
    } catch (...) {
        return std::unexpected(SceneError::ResourceExhausted);
    }
    for (auto &[guid, body] : m_bodies) {
        static_cast<void>(guid);
        if (body.settings.motion == RigidBodyMotion::Static) {
            continue;
        }
        const auto state = m_world->readBody(body.handle);
        auto *transform = scene.findComponent<Transform>(body.object);
        if (!state || transform == nullptr) {
            continue;
        }
        transform->position.x = state->position.x;
        transform->position.y = state->position.y;
        transform->rotation = math::Quat::fromAxisAngle({0.0F, 0.0F, 1.0F}, state->angle);
        body.position = state->position;
        body.angle = angle2D(transform->rotation);
    }
    for (auto &[guid, character] : m_characters) {
        static_cast<void>(guid);
        const auto state = m_world->readCharacter(character.handle);
        auto *transform = scene.findComponent<Transform>(character.object);
        if (state && transform != nullptr) {
            transform->position.x = state->position.x;
            transform->position.y = state->position.y;
        }
    }
    return {};
}

physics2d::BodyHandle ScenePhysics2D::find(const GameObject &object) const noexcept {
    const auto found = m_bodies.find(object.getGuid());
    return found != m_bodies.end() && found->second.object == object.getHandle() ? found->second.handle
                                                                                 : physics2d::BodyHandle{};
}

bool ScenePhysics2D::setVelocity(const GameObject &object, math::Vec2 value) noexcept {
    return m_world && !object.isPendingDestroy() && object.isActiveInHierarchy() &&
           m_world->setVelocity(find(object), value);
}

bool ScenePhysics2D::applyImpulse(const GameObject &object, math::Vec2 value) noexcept {
    return m_world && !object.isPendingDestroy() && object.isActiveInHierarchy() &&
           m_world->applyImpulse(find(object), value);
}

bool ScenePhysics2D::moveCharacter(const GameObject &object, math::Vec2 velocity, float jump_speed) noexcept {
    if (!m_world || object.isPendingDestroy() || !object.isActiveInHierarchy()) {
        return false;
    }
    const auto entry = m_characters.find(object.getGuid());
    return entry != m_characters.end() && entry->second.object == object.getHandle() &&
           m_world->moveCharacter(entry->second.handle, velocity, jump_speed);
}

void ScenePhysics2D::clear() noexcept {
    m_joints.clear();
    m_characters.clear();
    m_bodies.clear();
    m_contours.clear();
    m_world.reset();
}

} // namespace star::scene_detail
