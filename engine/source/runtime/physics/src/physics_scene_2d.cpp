#include "physics/physics_scene_2d.hpp"

#include "jobs/external_tasks.hpp"

#include <box2d/box2d.h>

#include <algorithm>
#include <cmath>
#include <mutex>
#include <new>
#include <tuple>
#include <utility>
#include <vector>

namespace star::physics2d {
namespace {

b2Vec2 toBox2D(math::Vec2 value) { return {value.x, value.y}; }
math::Vec2 fromBox2D(b2Vec2 value) { return {value.x, value.y}; }

bool isFinite(math::Vec2 value) { return std::isfinite(value.x) && std::isfinite(value.y); }
bool isPositive(float value) { return std::isfinite(value) && value > 0.0F; }
bool isNonNegative(float value) { return std::isfinite(value) && value >= 0.0F; }

bool areFinite(const std::vector<math::Vec2> &points) {
    return std::ranges::all_of(points, [](math::Vec2 point) { return isFinite(point); });
}

// Rejects self-intersecting or concave outlines before Box2D builds a hull from them.
bool isConvexPolygon(const std::vector<math::Vec2> &points) {
    const std::size_t count = points.size();
    if (count < 3) {
        return false;
    }
    float sign = 0.0F;
    for (std::size_t index = 0; index < count; ++index) {
        const math::Vec2 first = points[index];
        const math::Vec2 second = points[(index + 1) % count];
        const math::Vec2 third = points[(index + 2) % count];
        const float cross = (second.x - first.x) * (third.y - second.y) - (second.y - first.y) * (third.x - second.x);
        if (std::abs(cross) < 1.0e-6F) {
            return false;
        }
        if (sign == 0.0F) {
            sign = cross;
        } else if ((cross > 0.0F) != (sign > 0.0F)) {
            return false;
        }
    }
    return true;
}

bool isValid(const BodyDescriptor &descriptor) {
    if (descriptor.motion > MotionType::Dynamic || !isFinite(descriptor.position) || !std::isfinite(descriptor.angle) ||
        !isPositive(descriptor.density) || !std::isfinite(descriptor.friction) || descriptor.friction < 0.0F ||
        !std::isfinite(descriptor.restitution) || descriptor.restitution < 0.0F || descriptor.restitution > 1.0F ||
        !std::isfinite(descriptor.linear_damping) || descriptor.linear_damping < 0.0F ||
        !std::isfinite(descriptor.gravity_scale) || descriptor.category_bits == 0) {
        return false;
    }
    return std::visit(
        [&descriptor](const auto &shape) {
            using Shape = std::remove_cvref_t<decltype(shape)>;
            if constexpr (std::same_as<Shape, BoxCollider>) {
                return isPositive(shape.half_extents.x) && isPositive(shape.half_extents.y) && isFinite(shape.offset) &&
                       std::isfinite(shape.angle);
            } else if constexpr (std::same_as<Shape, CircleCollider>) {
                return isPositive(shape.radius) && isFinite(shape.offset);
            } else if constexpr (std::same_as<Shape, CapsuleCollider>) {
                return isPositive(shape.radius) && isNonNegative(shape.half_height) && isFinite(shape.offset);
            } else if constexpr (std::same_as<Shape, PolygonCollider>) {
                return shape.points.size() >= 3 && shape.points.size() <= B2_MAX_POLYGON_VERTICES &&
                       areFinite(shape.points) && isFinite(shape.offset) && std::isfinite(shape.angle);
            } else if constexpr (std::same_as<Shape, ContourCollider>) {
                return !shape.contours.empty() && descriptor.motion == MotionType::Static &&
                       std::ranges::all_of(shape.contours, [](const std::vector<math::Vec2> &contour) {
                           return contour.size() >= 4 && areFinite(contour);
                       });
            } else {
                return shape.points.size() >= 2 && areFinite(shape.points);
            }
        },
        descriptor.collider);
}

bool isValid(const CharacterDescriptor &descriptor) {
    return isFinite(descriptor.position) && isPositive(descriptor.radius) && isNonNegative(descriptor.half_height) &&
           std::isfinite(descriptor.max_slope) && descriptor.max_slope > 0.0F &&
           descriptor.max_slope < math::pi * 0.5F && isNonNegative(descriptor.step_height) &&
           isNonNegative(descriptor.stick_distance) && std::isfinite(descriptor.gravity_scale);
}

struct BoxTask {
    b2TaskCallback *callback;
    void *context;
    std::mutex *worker;
    int count;
    ExternalTaskHandle *handle = nullptr;

    static void run(void *context) noexcept {
        const auto &task = *static_cast<const BoxTask *>(context);
        const std::lock_guard lock(*task.worker);
        task.callback(0, task.count, 0, task.context);
    }
};

void *enqueueTask(b2TaskCallback *callback, int count, int, void *task_context, void *user_context) noexcept {
    if (count <= 0) {
        return nullptr;
    }
    BoxTask task{callback, task_context, static_cast<std::mutex *>(user_context), count};
    auto queued = std::unique_ptr<BoxTask>(new (std::nothrow) BoxTask(task));
    if (!queued) {
        BoxTask::run(&task);
        return nullptr;
    }
    queued->handle = ExternalTasks::enqueue(BoxTask::run, queued.get());
    return queued->handle == nullptr ? nullptr : queued.release();
}

void finishTask(void *task, void *) noexcept {
    const std::unique_ptr<BoxTask> queued(static_cast<BoxTask *>(task));
    ExternalTasks::finish(queued->handle);
}

} // namespace

namespace detail {

struct Body {
    b2BodyId id{};
    BodyHandle handle;
    std::uint64_t user_data = 0;
    bool one_way = false;

    ~Body() {
        if (B2_IS_NON_NULL(id)) {
            b2DestroyBody(id);
        }
    }
};

struct Joint {
    b2JointId id{};
    JointHandle handle;
    BodyHandle first;
    BodyHandle second;

    ~Joint() {
        if (B2_IS_NON_NULL(id)) {
            b2DestroyJoint(id);
        }
    }
};

struct Character {
    // The kinematic body lets dynamic bodies collide with the character.
    b2BodyId body{};
    CharacterHandle handle;
    math::Vec2 position;
    math::Vec2 velocity;
    float radius = 0.0F;
    float half_height = 0.0F;
    float max_slope = 0.0F;
    float step_height = 0.0F;
    float stick_distance = 0.0F;
    float gravity_scale = 1.0F;
    float jump_speed = 0.0F;
    bool grounded = false;

    ~Character() {
        if (B2_IS_NON_NULL(body)) {
            b2DestroyBody(body);
        }
    }

    [[nodiscard]] b2Capsule mover() const {
        const float bottom = position.y + radius;
        return {{position.x, bottom}, {position.x, bottom + 2.0F * half_height}, radius};
    }

    [[nodiscard]] b2Vec2 bodyCenter() const { return {position.x, position.y + radius + half_height}; }
};

} // namespace detail

struct PhysicsScene::Impl {
    b2WorldId world{};
    b2Vec2 gravity{};
    std::mutex task_worker;
    SlotMap<std::unique_ptr<detail::Body>> bodies;
    SlotMap<std::unique_ptr<detail::Joint>> joints;
    SlotMap<std::unique_ptr<detail::Character>> characters;
    std::vector<ContactEvent> events;

    ~Impl() {
        characters.clear();
        joints.clear();
        bodies.clear();
        if (B2_IS_NON_NULL(world)) {
            b2DestroyWorld(world);
        }
    }

    static const detail::Body *getBodyForShape(b2ShapeId shape) {
        return b2Shape_IsValid(shape) ? static_cast<const detail::Body *>(b2Body_GetUserData(b2Shape_GetBody(shape)))
                                      : nullptr;
    }

    // One-way colliders drop every contact whose normal does not point away from the platform top,
    // which lets a body travel upward through the surface and land on it from above.
    static bool filterOneWay(b2ShapeId shape_a, b2ShapeId shape_b, b2Manifold *manifold, void *) {
        const auto *first = getBodyForShape(shape_a);
        const auto *second = getBodyForShape(shape_b);
        if (first == nullptr || second == nullptr || first->one_way == second->one_way) {
            return true;
        }
        // The manifold normal points from shape A to shape B.
        const float height = first->one_way ? manifold->normal.y : -manifold->normal.y;
        return height > 0.0F;
    }

    void appendEvent(b2ShapeId first_shape, b2ShapeId second_shape, bool touching) {
        const auto *first = getBodyForShape(first_shape);
        const auto *second = getBodyForShape(second_shape);
        if (first == nullptr || second == nullptr) {
            return;
        }
        if (first->handle.getIndex() > second->handle.getIndex()) {
            std::swap(first, second);
        }
        events.push_back({first->handle, second->handle, first->user_data, second->user_data, touching});
    }

    void updateCharacter(detail::Character &character, float time_step) {
        const auto filter = b2DefaultQueryFilter();
        character.velocity.y += gravity.y * character.gravity_scale * time_step;
        if (character.jump_speed > 0.0F) {
            if (character.grounded) {
                character.velocity.y = character.jump_speed;
            }
            character.jump_speed = 0.0F;
        }

        auto mover = character.mover();
        const b2Vec2 target{character.velocity.x * time_step, character.velocity.y * time_step};
        b2CollisionPlane planes[kMaxCharacterPlanes];
        struct Collector {
            b2CollisionPlane *planes;
            int count = 0;
        } collector{planes};
        b2World_CollideMover(
            world, &mover, filter,
            [](b2ShapeId, const b2PlaneResult *result, void *context) {
                auto &target_collector = *static_cast<Collector *>(context);
                if (!result->hit || target_collector.count >= kMaxCharacterPlanes) {
                    return target_collector.count < kMaxCharacterPlanes;
                }
                auto &plane = target_collector.planes[target_collector.count++];
                plane.plane = result->plane;
                plane.pushLimit = 0.01F;
                plane.push = 0.0F;
                plane.clipVelocity = true;
                return target_collector.count < kMaxCharacterPlanes;
            },
            &collector);

        const auto solved = b2SolvePlanes(target, planes, collector.count);
        const math::Vec2 solved_translation = fromBox2D(solved.translation);
        character.position = {character.position.x + solved_translation.x, character.position.y + solved_translation.y};
        character.velocity = fromBox2D(b2ClipVector(toBox2D(character.velocity), planes, collector.count));

        if (character.grounded && std::abs(target.x) > 1.0e-5F &&
            std::abs(solved.translation.x) < std::abs(target.x) * 0.99F) {
            tryStepUp(character, target.x, filter);
        }

        placeCharacter(character);
        mover = character.mover();
        const float drop = b2World_CastMover(world, &mover, {0.0F, -character.stick_distance}, filter);
        character.grounded = drop < 1.0F && character.velocity.y <= 0.0F;
        if (character.grounded) {
            character.velocity.y = 0.0F;
            // Casts include the speculative contact margin, so stop just short of the reported hit.
            constexpr float contact_margin = 0.01F;
            character.position.y -= std::max(character.stick_distance * drop - contact_margin, 0.0F);
            placeCharacter(character);
        }
    }

    void tryStepUp(detail::Character &character, float horizontal, const b2QueryFilter &filter) {
        if (character.step_height <= 0.0F) {
            return;
        }
        auto raised = character.mover();
        raised.center1.y += character.step_height;
        raised.center2.y += character.step_height;
        const float allowed = b2World_CastMover(world, &raised, {horizontal, 0.0F}, filter);
        if (allowed <= 0.5F) {
            return;
        }
        auto probe = raised;
        probe.center1.x += horizontal * allowed;
        probe.center2.x += horizontal * allowed;
        const float fall = b2World_CastMover(world, &probe, {0.0F, -character.step_height}, filter);
        if (fall > 1.0F) {
            return;
        }
        character.position.x += horizontal * allowed;
        character.position.y += character.step_height - character.step_height * fall;
    }

    void placeCharacter(detail::Character &character) {
        b2Body_SetTransform(character.body, character.bodyCenter(), b2MakeRot(0.0F));
    }

    static constexpr int kMaxCharacterPlanes = 8;
};

PhysicsScene::PhysicsScene(std::unique_ptr<Impl> impl) : m_impl(std::move(impl)) {}
PhysicsScene::PhysicsScene(PhysicsScene &&) noexcept = default;
PhysicsScene &PhysicsScene::operator=(PhysicsScene &&) noexcept = default;
PhysicsScene::~PhysicsScene() = default;

std::expected<PhysicsScene, Error> PhysicsScene::create(math::Vec2 gravity) {
    if (!isFinite(gravity)) {
        return std::unexpected(Error::InvalidArgument);
    }
    auto impl = std::unique_ptr<Impl>(new (std::nothrow) Impl);
    if (!impl) {
        return std::unexpected(Error::AllocationFailed);
    }
    auto definition = b2DefaultWorldDef();
    definition.gravity = toBox2D(gravity);
    definition.workerCount = 1;
    definition.enqueueTask = enqueueTask;
    definition.finishTask = finishTask;
    definition.userTaskContext = &impl->task_worker;
    impl->gravity = definition.gravity;
    impl->world = b2CreateWorld(&definition);
    if (B2_IS_NULL(impl->world)) {
        return std::unexpected(Error::BackendFailure);
    }
    b2World_SetPreSolveCallback(impl->world, &Impl::filterOneWay, nullptr);
    return PhysicsScene(std::move(impl));
}

std::expected<BodyHandle, Error> PhysicsScene::createBody(const BodyDescriptor &descriptor) {
    if (!m_impl || !isValid(descriptor)) {
        return std::unexpected(Error::InvalidArgument);
    }
    auto body = std::unique_ptr<detail::Body>(new (std::nothrow) detail::Body);
    if (!body) {
        return std::unexpected(Error::AllocationFailed);
    }
    body->user_data = descriptor.user_data;
    body->one_way = descriptor.one_way;
    auto body_definition = b2DefaultBodyDef();
    constexpr b2BodyType body_types[] = {b2_staticBody, b2_kinematicBody, b2_dynamicBody};
    body_definition.type = body_types[static_cast<std::size_t>(descriptor.motion)];
    body_definition.userData = body.get();
    body_definition.position = toBox2D(descriptor.position);
    body_definition.rotation = b2MakeRot(descriptor.angle);
    body_definition.linearDamping = descriptor.linear_damping;
    body_definition.gravityScale = descriptor.gravity_scale;
    body_definition.fixedRotation = descriptor.fixed_rotation;
    body_definition.isBullet = descriptor.continuous;
    body->id = b2CreateBody(m_impl->world, &body_definition);
    if (B2_IS_NULL(body->id)) {
        return std::unexpected(Error::BackendFailure);
    }

    auto shape_definition = b2DefaultShapeDef();
    shape_definition.density = descriptor.density;
    shape_definition.material.friction = descriptor.friction;
    shape_definition.material.restitution = descriptor.restitution;
    shape_definition.filter.categoryBits = descriptor.category_bits;
    shape_definition.filter.maskBits = descriptor.collision_mask;
    shape_definition.enableContactEvents = descriptor.motion != MotionType::Static;
    bool shape_created = false;
    if (const auto *box = std::get_if<BoxCollider>(&descriptor.collider)) {
        const auto polygon =
            b2MakeOffsetBox(box->half_extents.x, box->half_extents.y, toBox2D(box->offset), b2MakeRot(box->angle));
        shape_created = B2_IS_NON_NULL(b2CreatePolygonShape(body->id, &shape_definition, &polygon));
    } else if (const auto *circle = std::get_if<CircleCollider>(&descriptor.collider)) {
        const b2Circle geometry{toBox2D(circle->offset), circle->radius};
        shape_created = B2_IS_NON_NULL(b2CreateCircleShape(body->id, &shape_definition, &geometry));
    } else if (const auto *capsule = std::get_if<CapsuleCollider>(&descriptor.collider)) {
        const b2Capsule geometry{{capsule->offset.x, capsule->offset.y - capsule->half_height},
                                 {capsule->offset.x, capsule->offset.y + capsule->half_height},
                                 capsule->radius};
        shape_created = B2_IS_NON_NULL(b2CreateCapsuleShape(body->id, &shape_definition, &geometry));
    } else if (const auto *polygon = std::get_if<PolygonCollider>(&descriptor.collider)) {
        if (!isConvexPolygon(polygon->points)) {
            return std::unexpected(Error::InvalidArgument);
        }
        std::vector<b2Vec2> points;
        points.reserve(polygon->points.size());
        const b2Rot rotation = b2MakeRot(polygon->angle);
        for (const auto &point : polygon->points) {
            const b2Vec2 rotated = b2RotateVector(rotation, toBox2D(point));
            points.push_back({rotated.x + polygon->offset.x, rotated.y + polygon->offset.y});
        }
        const b2Hull hull = b2ComputeHull(points.data(), static_cast<int>(points.size()));
        if (hull.count == 0 || hull.count != static_cast<int>(points.size())) {
            return std::unexpected(Error::InvalidArgument);
        }
        const b2Polygon geometry = b2MakePolygon(&hull, 0.0F);
        shape_created = B2_IS_NON_NULL(b2CreatePolygonShape(body->id, &shape_definition, &geometry));
    } else if (const auto *contours = std::get_if<ContourCollider>(&descriptor.collider)) {
        // Each contour becomes one closed chain. Box2D clones the points, so the scratch buffer can be reused.
        shape_created = true;
        for (const auto &contour : contours->contours) {
            std::vector<b2Vec2> points;
            points.reserve(contour.size());
            for (const auto point : contour) {
                points.push_back(toBox2D(point));
            }
            auto chain_definition = b2DefaultChainDef();
            chain_definition.points = points.data();
            chain_definition.count = static_cast<int>(points.size());
            chain_definition.materials = &shape_definition.material;
            chain_definition.materialCount = 1;
            chain_definition.filter = shape_definition.filter;
            chain_definition.isLoop = true;
            if (B2_IS_NULL(b2CreateChain(body->id, &chain_definition))) {
                return std::unexpected(Error::BackendFailure);
            }
        }
        if (descriptor.one_way) {
            // Chains do not expose a pre-solve switch, so every generated segment shape opts in.
            const int shape_count = b2Body_GetShapeCount(body->id);
            std::vector<b2ShapeId> shapes(static_cast<std::size_t>(std::max(shape_count, 0)));
            if (shape_count > 0 && b2Body_GetShapes(body->id, shapes.data(), shape_count) > 0) {
                for (const auto segment : shapes) {
                    b2Shape_EnablePreSolveEvents(segment, true);
                }
            }
        }
    } else {
        const auto &chain = std::get<ChainCollider>(descriptor.collider);
        if (chain.points.size() == 2) {
            const b2Segment segment{toBox2D(chain.points[0]), toBox2D(chain.points[1])};
            shape_created = B2_IS_NON_NULL(b2CreateSegmentShape(body->id, &shape_definition, &segment));
        } else if (chain.points.size() >= 4) {
            std::vector<b2Vec2> points;
            points.reserve(chain.points.size());
            for (const auto &point : chain.points) {
                points.push_back(toBox2D(point));
            }
            auto chain_definition = b2DefaultChainDef();
            chain_definition.points = points.data();
            chain_definition.count = static_cast<int>(points.size());
            chain_definition.materials = &shape_definition.material;
            chain_definition.materialCount = 1;
            chain_definition.filter = shape_definition.filter;
            chain_definition.isLoop = chain.loop;
            shape_created = B2_IS_NON_NULL(b2CreateChain(body->id, &chain_definition));
        } else {
            return std::unexpected(Error::InvalidArgument);
        }
    }
    if (!shape_created) {
        return std::unexpected(Error::BackendFailure);
    }
    const auto handle = m_impl->bodies.emplace(std::move(body));
    if (!handle) {
        return std::unexpected(Error::AllocationFailed);
    }
    (*m_impl->bodies.get(*handle))->handle = *handle;
    return *handle;
}

bool PhysicsScene::destroyBody(BodyHandle body) {
    if (!m_impl || !m_impl->bodies.contains(body)) {
        return false;
    }
    // Box2D destroys attached joints with the body, so release them first.
    for (std::size_t index = 0; index < m_impl->joints.getSize();) {
        const auto handle = m_impl->joints.getHandleAt(index);
        const auto *joint = m_impl->joints.get(handle);
        if (joint != nullptr && ((*joint)->first == body || (*joint)->second == body)) {
            static_cast<void>(m_impl->joints.erase(handle));
        } else {
            ++index;
        }
    }
    return m_impl->bodies.erase(body);
}

std::optional<BodyState> PhysicsScene::readBody(BodyHandle body) const {
    const auto *entry = m_impl ? m_impl->bodies.get(body) : nullptr;
    if (entry == nullptr) {
        return std::nullopt;
    }
    const auto id = (*entry)->id;
    return BodyState{fromBox2D(b2Body_GetPosition(id)), b2Rot_GetAngle(b2Body_GetRotation(id)),
                     fromBox2D(b2Body_GetLinearVelocity(id)), b2Body_IsAwake(id)};
}

bool PhysicsScene::setVelocity(BodyHandle body, math::Vec2 velocity) {
    const auto *entry = m_impl ? m_impl->bodies.get(body) : nullptr;
    if (entry == nullptr || !isFinite(velocity) || b2Body_GetType((*entry)->id) == b2_staticBody) {
        return false;
    }
    b2Body_SetLinearVelocity((*entry)->id, toBox2D(velocity));
    return true;
}

bool PhysicsScene::setTransform(BodyHandle body, math::Vec2 position, float angle) {
    const auto *entry = m_impl ? m_impl->bodies.get(body) : nullptr;
    if (entry == nullptr || !isFinite(position) || !std::isfinite(angle)) {
        return false;
    }
    b2Body_SetTransform((*entry)->id, toBox2D(position), b2MakeRot(angle));
    return true;
}

bool PhysicsScene::applyImpulse(BodyHandle body, math::Vec2 impulse) {
    const auto *entry = m_impl ? m_impl->bodies.get(body) : nullptr;
    if (entry == nullptr || !isFinite(impulse) || b2Body_GetType((*entry)->id) != b2_dynamicBody) {
        return false;
    }
    b2Body_ApplyLinearImpulseToCenter((*entry)->id, toBox2D(impulse), true);
    return true;
}

std::expected<JointHandle, Error> PhysicsScene::createJoint(const JointDescriptor &descriptor) {
    const auto *first = m_impl ? m_impl->bodies.get(descriptor.first) : nullptr;
    const auto *second = m_impl ? m_impl->bodies.get(descriptor.second) : nullptr;
    if (first == nullptr || second == nullptr || descriptor.first == descriptor.second) {
        return std::unexpected(Error::InvalidArgument);
    }
    auto joint = std::unique_ptr<detail::Joint>(new (std::nothrow) detail::Joint);
    if (!joint) {
        return std::unexpected(Error::AllocationFailed);
    }
    joint->first = descriptor.first;
    joint->second = descriptor.second;
    const b2BodyId body_a = (*first)->id;
    const b2BodyId body_b = (*second)->id;
    joint->id = std::visit(
        [&](const auto &constraint) -> b2JointId {
            using Constraint = std::remove_cvref_t<decltype(constraint)>;
            if constexpr (std::same_as<Constraint, DistanceJoint>) {
                auto definition = b2DefaultDistanceJointDef();
                definition.bodyIdA = body_a;
                definition.bodyIdB = body_b;
                definition.localAnchorA = b2Body_GetLocalPoint(body_a, toBox2D(constraint.first_anchor));
                definition.localAnchorB = b2Body_GetLocalPoint(body_b, toBox2D(constraint.second_anchor));
                definition.length =
                    std::max(b2Distance(toBox2D(constraint.first_anchor), toBox2D(constraint.second_anchor)), 0.01F);
                definition.enableSpring = constraint.enable_spring;
                definition.hertz = constraint.hertz;
                definition.dampingRatio = constraint.damping_ratio;
                definition.enableLimit = constraint.max_length > constraint.min_length;
                definition.minLength = constraint.min_length;
                definition.maxLength = constraint.max_length;
                return b2CreateDistanceJoint(m_impl->world, &definition);
            } else if constexpr (std::same_as<Constraint, RevoluteJoint>) {
                auto definition = b2DefaultRevoluteJointDef();
                definition.bodyIdA = body_a;
                definition.bodyIdB = body_b;
                definition.localAnchorA = b2Body_GetLocalPoint(body_a, toBox2D(constraint.anchor));
                definition.localAnchorB = b2Body_GetLocalPoint(body_b, toBox2D(constraint.anchor));
                definition.referenceAngle =
                    b2Rot_GetAngle(b2Body_GetRotation(body_b)) - b2Rot_GetAngle(b2Body_GetRotation(body_a));
                definition.enableLimit = constraint.enable_limit;
                definition.lowerAngle = constraint.lower_angle;
                definition.upperAngle = constraint.upper_angle;
                definition.enableMotor = constraint.enable_motor;
                definition.motorSpeed = constraint.motor_speed;
                definition.maxMotorTorque = constraint.max_motor_torque;
                return b2CreateRevoluteJoint(m_impl->world, &definition);
            } else if constexpr (std::same_as<Constraint, PrismaticJoint>) {
                auto definition = b2DefaultPrismaticJointDef();
                definition.bodyIdA = body_a;
                definition.bodyIdB = body_b;
                definition.localAnchorA = b2Body_GetLocalPoint(body_a, toBox2D(constraint.anchor));
                definition.localAnchorB = b2Body_GetLocalPoint(body_b, toBox2D(constraint.anchor));
                definition.localAxisA = b2Body_GetLocalVector(body_a, toBox2D(constraint.axis));
                definition.referenceAngle =
                    b2Rot_GetAngle(b2Body_GetRotation(body_b)) - b2Rot_GetAngle(b2Body_GetRotation(body_a));
                definition.enableLimit = constraint.enable_limit;
                definition.lowerTranslation = constraint.lower_translation;
                definition.upperTranslation = constraint.upper_translation;
                definition.enableMotor = constraint.enable_motor;
                definition.motorSpeed = constraint.motor_speed;
                definition.maxMotorForce = constraint.max_motor_force;
                return b2CreatePrismaticJoint(m_impl->world, &definition);
            } else {
                auto definition = b2DefaultWeldJointDef();
                definition.bodyIdA = body_a;
                definition.bodyIdB = body_b;
                definition.localAnchorA = b2Body_GetLocalPoint(body_a, toBox2D(constraint.anchor));
                definition.localAnchorB = b2Body_GetLocalPoint(body_b, toBox2D(constraint.anchor));
                definition.referenceAngle =
                    b2Rot_GetAngle(b2Body_GetRotation(body_b)) - b2Rot_GetAngle(b2Body_GetRotation(body_a));
                definition.linearHertz = constraint.linear_hertz;
                definition.angularHertz = constraint.angular_hertz;
                return b2CreateWeldJoint(m_impl->world, &definition);
            }
        },
        descriptor.constraint);
    if (B2_IS_NULL(joint->id)) {
        return std::unexpected(Error::BackendFailure);
    }
    const auto handle = m_impl->joints.emplace(std::move(joint));
    if (!handle) {
        return std::unexpected(Error::AllocationFailed);
    }
    (*m_impl->joints.get(*handle))->handle = *handle;
    return *handle;
}

bool PhysicsScene::destroyJoint(JointHandle joint) { return m_impl && m_impl->joints.erase(joint); }

std::expected<CharacterHandle, Error> PhysicsScene::createCharacter(const CharacterDescriptor &descriptor) {
    if (!m_impl || !isValid(descriptor)) {
        return std::unexpected(Error::InvalidArgument);
    }
    auto character = std::unique_ptr<detail::Character>(new (std::nothrow) detail::Character);
    if (!character) {
        return std::unexpected(Error::AllocationFailed);
    }
    character->position = descriptor.position;
    character->radius = descriptor.radius;
    character->half_height = descriptor.half_height;
    character->max_slope = descriptor.max_slope;
    character->step_height = descriptor.step_height;
    character->stick_distance = descriptor.stick_distance;
    character->gravity_scale = descriptor.gravity_scale;

    auto body_definition = b2DefaultBodyDef();
    body_definition.type = b2_kinematicBody;
    body_definition.position = character->bodyCenter();
    body_definition.rotation = b2MakeRot(0.0F);
    character->body = b2CreateBody(m_impl->world, &body_definition);
    if (B2_IS_NULL(character->body)) {
        return std::unexpected(Error::BackendFailure);
    }
    auto shape_definition = b2DefaultShapeDef();
    shape_definition.density = 1.0F;
    shape_definition.material.friction = 0.0F;
    const b2Capsule local{{0.0F, -descriptor.half_height}, {0.0F, descriptor.half_height}, descriptor.radius};
    if (B2_IS_NULL(b2CreateCapsuleShape(character->body, &shape_definition, &local))) {
        return std::unexpected(Error::BackendFailure);
    }
    const auto handle = m_impl->characters.emplace(std::move(character));
    if (!handle) {
        return std::unexpected(Error::AllocationFailed);
    }
    (*m_impl->characters.get(*handle))->handle = *handle;
    return *handle;
}

bool PhysicsScene::destroyCharacter(CharacterHandle character) { return m_impl && m_impl->characters.erase(character); }

std::optional<CharacterState> PhysicsScene::readCharacter(CharacterHandle character) const {
    const auto *entry = m_impl ? m_impl->characters.get(character) : nullptr;
    if (entry == nullptr) {
        return std::nullopt;
    }
    const auto &value = **entry;
    return CharacterState{value.position, value.velocity, value.grounded};
}

bool PhysicsScene::moveCharacter(CharacterHandle character, math::Vec2 velocity, float jump_speed) {
    auto *entry = m_impl ? m_impl->characters.get(character) : nullptr;
    if (entry == nullptr || !isFinite(velocity) || !std::isfinite(jump_speed) || jump_speed < 0.0F) {
        return false;
    }
    auto &value = **entry;
    value.velocity = velocity;
    value.jump_speed = jump_speed;
    return true;
}

std::span<const ContactEvent> PhysicsScene::step() { return step(fixed_step); }

std::span<const ContactEvent> PhysicsScene::step(float time_step) {
    if (!m_impl || !isPositive(time_step)) {
        return {};
    }
    for (std::size_t index = 0; index < m_impl->characters.getSize(); ++index) {
        auto *character = m_impl->characters.get(m_impl->characters.getHandleAt(index));
        if (character != nullptr) {
            m_impl->updateCharacter(**character, time_step);
        }
    }
    b2World_Step(m_impl->world, time_step, 4);
    const auto events = b2World_GetContactEvents(m_impl->world);
    m_impl->events.clear();
    for (int index = 0; index < events.beginCount; ++index) {
        const auto &event = events.beginEvents[index];
        m_impl->appendEvent(event.shapeIdA, event.shapeIdB, true);
    }
    for (int index = 0; index < events.endCount; ++index) {
        const auto &event = events.endEvents[index];
        m_impl->appendEvent(event.shapeIdA, event.shapeIdB, false);
    }
    std::ranges::stable_sort(m_impl->events, {}, [](const ContactEvent &event) {
        return std::tuple{event.first.getIndex(), event.second.getIndex()};
    });
    return m_impl->events;
}

std::optional<RayHit> PhysicsScene::raycast(math::Vec2 origin, math::Vec2 translation, std::uint32_t layer_mask,
                                            BodyHandle ignore) const {
    if (!m_impl || !isFinite(origin) || !isFinite(translation) || translation == math::Vec2{}) {
        return std::nullopt;
    }
    struct Query {
        BodyHandle ignore;
        std::optional<RayHit> hit;
    } query{ignore, std::nullopt};
    auto filter = b2DefaultQueryFilter();
    filter.maskBits = layer_mask;
    b2World_CastRay(
        m_impl->world, toBox2D(origin), toBox2D(translation), filter,
        [](b2ShapeId shape, b2Vec2 point, b2Vec2 normal, float fraction, void *context) {
            auto &result = *static_cast<Query *>(context);
            const auto *body = Impl::getBodyForShape(shape);
            if (body == nullptr || body->handle == result.ignore) {
                return -1.0F;
            }
            result.hit = RayHit{body->handle, body->user_data, fromBox2D(point), fromBox2D(normal), fraction};
            return fraction;
        },
        &query);
    return query.hit;
}

} // namespace star::physics2d
