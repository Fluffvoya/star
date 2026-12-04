#include "scene_physics_3d.hpp"

#include "asset/model_asset.hpp"
#include "platform/mapped_file.hpp"

#include <algorithm>
#include <cmath>
#include <utility>

namespace star::scene_detail {
namespace {

SceneError sceneError(physics3d::Error error) {
    switch (error) {
    case physics3d::Error::InvalidArgument:
        return SceneError::InvalidComponent;
    case physics3d::Error::AllocationFailed:
        return SceneError::ResourceExhausted;
    case physics3d::Error::BackendFailure:
        return SceneError::TaskFailed;
    }
    return SceneError::TaskFailed;
}

math::Vec3 scaled(math::Vec3 point, math::Vec3 scale) {
    return {point.x * scale.x, point.y * scale.y, point.z * scale.z};
}

bool sameRotation(math::Quat first, math::Quat second) {
    return first.x == second.x && first.y == second.y && first.z == second.z && first.w == second.w;
}

} // namespace

bool ScenePhysics3D::setColliderDirectory(const std::filesystem::path &directory) noexcept {
    if (m_world) {
        return false;
    }
    try {
        m_collider_directory = directory;
        return true;
    } catch (...) {
        return false;
    }
}

std::expected<physics3d::CompoundConvexCollider, SceneError> ScenePhysics3D::readConvexModel(Guid model) const {
    if (!model.isValid() || m_collider_directory.empty()) {
        return std::unexpected(SceneError::InvalidComponent);
    }
    const auto file = MappedFile::open(m_collider_directory / (model.toString() + ".smdl"));
    if (!file) {
        return std::unexpected(SceneError::InvalidComponent);
    }
    const auto asset = readModelAsset(file->getBytes());
    if (!asset) {
        return std::unexpected(SceneError::InvalidComponent);
    }
    physics3d::CompoundConvexCollider collider;
    collider.parts.reserve(asset->parts.size());
    for (const auto &part : asset->parts) {
        auto &hull = collider.parts.emplace_back();
        hull.points.reserve(part.vertices.size());
        for (const auto &vertex : part.vertices) {
            hull.points.push_back(vertex.position);
        }
    }
    return collider;
}

std::expected<physics3d::ColliderShape, SceneError> ScenePhysics3D::makeShape(const Collider &collider,
                                                                            math::Vec3 scale) {
    using namespace physics3d;
    const math::Vec3 absolute{std::abs(scale.x), std::abs(scale.y), std::abs(scale.z)};
    if (!std::isfinite(absolute.x) || !std::isfinite(absolute.y) || !std::isfinite(absolute.z) ||
        absolute.x == 0.0F || absolute.y == 0.0F || absolute.z == 0.0F) {
        return std::unexpected(SceneError::InvalidComponent);
    }
    return std::visit(
        [&](const auto &shape) -> std::expected<ColliderShape, SceneError> {
            using Shape = std::remove_cvref_t<decltype(shape)>;
            const auto radial_scale = std::max(absolute.x, absolute.z);
            if constexpr (std::same_as<Shape, BoxCollider3D>) {
                return BoxCollider{scaled(shape.half_extents, absolute)};
            } else if constexpr (std::same_as<Shape, SphereCollider3D>) {
                return SphereCollider{shape.radius * std::max(radial_scale, absolute.y)};
            } else if constexpr (std::same_as<Shape, CapsuleCollider3D>) {
                return CapsuleCollider{shape.half_height * absolute.y, shape.radius * radial_scale};
            } else if constexpr (std::same_as<Shape, CylinderCollider3D>) {
                return CylinderCollider{shape.half_height * absolute.y, shape.radius * radial_scale};
            } else {
                auto cached = m_colliders.find(shape.model);
                if (cached == m_colliders.end()) {
                    auto model = readConvexModel(shape.model);
                    if (!model) {
                        return std::unexpected(model.error());
                    }
                    cached = m_colliders.emplace(shape.model, std::move(*model)).first;
                }
                auto compound = cached->second;
                for (auto &hull : compound.parts) {
                    for (auto &point : hull.points) {
                        point = scaled(point, scale);
                    }
                }
                return compound;
            }
        },
        collider);
}

std::expected<void, SceneError> ScenePhysics3D::synchronize(const Scene &scene, const GameObject &object,
                                                            const RigidBody3D &settings, const Transform &transform) {
    const auto handle = object.getHandle();
    std::optional<Collider> collider;
    std::size_t shape_count = 0;
    const auto find_shape = [&]<class Shape>() {
        if (const auto *shape = scene.findComponent<Shape>(handle)) {
            collider = *shape;
            ++shape_count;
        }
    };
    find_shape.operator()<BoxCollider3D>();
    find_shape.operator()<SphereCollider3D>();
    find_shape.operator()<CapsuleCollider3D>();
    find_shape.operator()<CylinderCollider3D>();
    find_shape.operator()<ConvexCollider3D>();
    if (!collider) {
        return {};
    }
    if (shape_count != 1 || settings.motion > RigidBodyMotion::Dynamic || object.getParent() != nullptr ||
        scene.findComponent<RigidBody2D>(handle) != nullptr) {
        return std::unexpected(SceneError::InvalidComponent);
    }
    if (auto *convex = std::get_if<ConvexCollider3D>(&*collider); convex && !convex->model.isValid()) {
        if (const auto *renderer = scene.findComponent<MeshRenderer>(handle)) {
            convex->model = renderer->mesh;
        }
    }
    const auto &guid = object.getGuid();
    if (const auto entry = m_bodies.find(guid); entry != m_bodies.end()) {
        auto &body = entry->second;
        if (body.object == handle && body.settings == settings && body.collider == *collider &&
            body.scale == transform.scale) {
            if ((body.position != transform.position || !sameRotation(body.rotation, transform.rotation)) &&
                !m_world->setTransform(body.handle, transform.position, transform.rotation)) {
                return std::unexpected(SceneError::InvalidComponent);
            }
            body.position = transform.position;
            body.rotation = transform.rotation;
            body.seen = true;
            return {};
        }
    }
    auto shape = makeShape(*collider, transform.scale);
    if (!shape) {
        return std::unexpected(shape.error());
    }
    if (!m_world) {
        auto world = physics3d::PhysicsScene::create();
        if (!world) {
            return std::unexpected(sceneError(world.error()));
        }
        m_world.emplace(std::move(*world));
    }
    constexpr physics3d::MotionType motions[]{physics3d::MotionType::Static, physics3d::MotionType::Kinematic,
                                              physics3d::MotionType::Dynamic};
    const physics3d::BodyDescriptor descriptor{
        .motion = motions[static_cast<std::size_t>(settings.motion)],
        .collider = std::move(*shape),
        .position = transform.position,
        .rotation = transform.rotation,
        .mass = settings.mass,
        .friction = settings.friction,
        .restitution = settings.restitution,
        .linear_damping = settings.linear_damping,
        .gravity_scale = settings.gravity_scale,
        .continuous = settings.continuous,
        .allow_sleep = settings.allow_sleep,
    };
    const auto [slot, inserted] = m_bodies.try_emplace(guid);
    const auto created = m_world->createBody(descriptor);
    if (!created) {
        if (const auto *convex = std::get_if<ConvexCollider3D>(&*collider); convex != nullptr) {
            m_colliders.erase(convex->model);
        }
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
    slot->second = {handle, *created, settings, *collider, transform.scale, transform.position, transform.rotation, true};
    return {};
}

std::expected<void, SceneError> ScenePhysics3D::step(Scene &scene, float time_step) noexcept {
    for (auto &[guid, body] : m_bodies) {
        body.seen = false;
    }
    std::expected<void, SceneError> status;
    const auto visited = scene.each<const RigidBody3D, const Transform>(
        [&](ObjectHandle handle, const RigidBody3D &settings, const Transform &transform) noexcept {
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
    if (const auto stepped = m_world->step(time_step); !stepped) {
        return std::unexpected(sceneError(stepped.error()));
    }
    for (auto &[guid, body] : m_bodies) {
        if (body.settings.motion == RigidBodyMotion::Static) {
            continue;
        }
        const auto state = m_world->readBody(body.handle);
        auto *transform = scene.findComponent<Transform>(body.object);
        if (state && transform != nullptr) {
            transform->position = body.position = state->position;
            transform->rotation = body.rotation = state->rotation;
        }
    }
    return {};
}

physics3d::BodyHandle ScenePhysics3D::find(const GameObject &object) const noexcept {
    const auto found = m_bodies.find(object.getGuid());
    return found != m_bodies.end() && found->second.object == object.getHandle() ? found->second.handle
                                                                                 : physics3d::BodyHandle{};
}

bool ScenePhysics3D::setVelocity(const GameObject &object, math::Vec3 value) noexcept {
    return m_world && !object.isPendingDestroy() && object.isActiveInHierarchy() &&
           m_world->setVelocity(find(object), value);
}

bool ScenePhysics3D::applyImpulse(const GameObject &object, math::Vec3 value) noexcept {
    return m_world && !object.isPendingDestroy() && object.isActiveInHierarchy() &&
           m_world->applyImpulse(find(object), value);
}

void ScenePhysics3D::clear() noexcept {
    m_bodies.clear();
    m_colliders.clear();
    m_world.reset();
}

} // namespace star::scene_detail
