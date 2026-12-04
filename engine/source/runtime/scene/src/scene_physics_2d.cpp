#include "scene_physics_2d.hpp"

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

} // namespace

std::expected<void, SceneError> ScenePhysics2D::synchronize(const Scene &scene, const GameObject &object,
                                                            const RigidBody2D &settings, const Transform &transform) {
    const auto handle = object.getHandle();
    const auto *box = scene.findComponent<BoxCollider2D>(handle);
    const auto *circle = scene.findComponent<CircleCollider2D>(handle);
    if (box == nullptr && circle == nullptr) {
        return {};
    }
    if ((box != nullptr && circle != nullptr) || settings.motion > RigidBodyMotion::Dynamic ||
        object.getParent() != nullptr || std::abs(transform.rotation.x) > 0.00001F ||
        std::abs(transform.rotation.y) > 0.00001F) {
        return std::unexpected(SceneError::InvalidComponent);
    }
    const auto &guid = object.getGuid();
    const math::Vec2 scale{transform.scale.x, transform.scale.y};
    const math::Vec2 position{transform.position.x, transform.position.y};
    const float angle = angle2D(transform.rotation);
    const Collider collider = box != nullptr ? Collider(*box) : Collider(*circle);
    auto entry = m_bodies.find(guid);
    if (entry != m_bodies.end()) {
        auto &body = entry->second;
        if (body.object == handle && body.settings == settings && body.collider == collider && body.scale == scale) {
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
    if (box != nullptr) {
        descriptor.collider =
            physics2d::BoxCollider{{box->half_extents.x * std::abs(scale.x), box->half_extents.y * std::abs(scale.y)},
                                   {box->offset.x * scale.x, box->offset.y * scale.y},
                                   box->angle};
    } else {
        descriptor.collider = physics2d::CircleCollider{circle->radius * std::max(std::abs(scale.x), std::abs(scale.y)),
                                                        {circle->offset.x * scale.x, circle->offset.y * scale.y}};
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
        static_cast<void>(m_world->destroyBody(slot->second.handle));
    }
    slot->second = {handle, *created, settings, collider, scale, position, angle, true};
    return {};
}

std::expected<void, SceneError> ScenePhysics2D::step(Scene &scene, float time_step) noexcept {
    for (auto &[guid, body] : m_bodies) {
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
    if (!m_world) {
        return {};
    }
    std::erase_if(m_bodies, [this](const auto &entry) {
        if (entry.second.seen) {
            return false;
        }
        static_cast<void>(m_world->destroyBody(entry.second.handle));
        return true;
    });
    try {
        static_cast<void>(m_world->step(time_step));
    } catch (...) {
        return std::unexpected(SceneError::ResourceExhausted);
    }
    for (auto &[guid, body] : m_bodies) {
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

void ScenePhysics2D::clear() noexcept {
    m_bodies.clear();
    m_world.reset();
}

} // namespace star::scene_detail
