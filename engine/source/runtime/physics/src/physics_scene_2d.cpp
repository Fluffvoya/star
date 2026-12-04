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

bool isValid(const BodyDescriptor &descriptor) {
    if (descriptor.motion > MotionType::Dynamic || !isFinite(descriptor.position) || !std::isfinite(descriptor.angle) ||
        !isPositive(descriptor.density) || !std::isfinite(descriptor.friction) || descriptor.friction < 0.0F ||
        !std::isfinite(descriptor.restitution) || descriptor.restitution < 0.0F || descriptor.restitution > 1.0F ||
        !std::isfinite(descriptor.linear_damping) || descriptor.linear_damping < 0.0F ||
        !std::isfinite(descriptor.gravity_scale) || descriptor.category_bits == 0) {
        return false;
    }
    if (const auto *box = std::get_if<BoxCollider>(&descriptor.collider)) {
        return isPositive(box->half_extents.x) && isPositive(box->half_extents.y) && isFinite(box->offset) &&
               std::isfinite(box->angle);
    }
    if (const auto *chain = std::get_if<ChainCollider>(&descriptor.collider)) {
        if (chain->contours.empty() || descriptor.motion != MotionType::Static) {
            return false;
        }
        return std::ranges::all_of(chain->contours, [](const std::vector<math::Vec2> &contour) {
            return contour.size() >= 4 && std::ranges::all_of(contour, isFinite);
        });
    }
    const auto &circle = std::get<CircleCollider>(descriptor.collider);
    return isPositive(circle.radius) && isFinite(circle.offset);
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

} // namespace detail

struct PhysicsScene::Impl {
    b2WorldId world{};
    std::mutex task_worker;
    SlotMap<std::unique_ptr<detail::Body>> bodies;
    std::vector<ContactEvent> events;

    ~Impl() {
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
    if (const auto *chain = std::get_if<ChainCollider>(&descriptor.collider)) {
        // Each contour becomes one closed chain. Box2D clones the points, so the scratch buffer can be reused.
        for (const auto &contour : chain->contours) {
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
        auto handle = m_impl->bodies.emplace(std::move(body));
        if (!handle) {
            return std::unexpected(Error::AllocationFailed);
        }
        (*m_impl->bodies.get(*handle))->handle = *handle;
        return *handle;
    }
    b2ShapeId shape;
    if (const auto *box = std::get_if<BoxCollider>(&descriptor.collider)) {
        const auto polygon =
            b2MakeOffsetBox(box->half_extents.x, box->half_extents.y, toBox2D(box->offset), b2MakeRot(box->angle));
        shape = b2CreatePolygonShape(body->id, &shape_definition, &polygon);
    } else {
        const auto &circle = std::get<CircleCollider>(descriptor.collider);
        const b2Circle geometry{toBox2D(circle.offset), circle.radius};
        shape = b2CreateCircleShape(body->id, &shape_definition, &geometry);
    }
    if (B2_IS_NULL(shape)) {
        return std::unexpected(Error::BackendFailure);
    }
    auto handle = m_impl->bodies.emplace(std::move(body));
    if (!handle) {
        return std::unexpected(Error::AllocationFailed);
    }
    (*m_impl->bodies.get(*handle))->handle = *handle;
    return *handle;
}

bool PhysicsScene::destroyBody(BodyHandle body) { return m_impl && m_impl->bodies.erase(body); }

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

std::span<const ContactEvent> PhysicsScene::step() { return step(fixed_step); }

std::span<const ContactEvent> PhysicsScene::step(float time_step) {
    if (!m_impl || !isPositive(time_step)) {
        return {};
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
