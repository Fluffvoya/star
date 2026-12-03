#include "test_support.hpp"

#include "physics/physics_scene_2d.hpp"
#include "physics/physics_scene_3d.hpp"

#include <cmath>
#include <limits>

namespace {

using namespace star::physics2d;
namespace p3 = star::physics3d;

STAR_TEST(physics2dDropsABodyAndReportsContactTransitions) {
    auto scene = PhysicsScene::create();
    STAR_CHECK(scene);
    BodyDescriptor floor_desc;
    floor_desc.collider = BoxCollider{{8.0F, 0.5F}, {}, 0.0F};
    floor_desc.position = {0.0F, -0.5F};
    floor_desc.user_data = 10;
    auto floor = scene->createBody(floor_desc);
    STAR_CHECK(floor);

    BodyDescriptor ball_desc;
    ball_desc.motion = MotionType::Dynamic;
    ball_desc.collider = CircleCollider{0.5F, {}};
    ball_desc.position = {0.0F, 4.0F};
    ball_desc.user_data = 20;
    auto ball = scene->createBody(ball_desc);
    STAR_CHECK(ball);

    int begin_count = 0;
    for (int step = 0; step < 120; ++step) {
        for (const auto &event : scene->step()) {
            if (event.touching) {
                STAR_CHECK(event.first == *floor && event.second == *ball);
                STAR_CHECK(event.first_user_data == 10 && event.second_user_data == 20);
                ++begin_count;
            }
        }
    }
    STAR_CHECK(begin_count == 1);
    const auto settled = scene->readBody(*ball);
    STAR_CHECK(settled && std::abs(settled->position.y - 0.5F) < 0.05F);

    STAR_CHECK(!scene->applyImpulse(*floor, {0.0F, 5.0F}));
    STAR_CHECK(scene->applyImpulse(*ball, {0.0F, 5.0F}));
    int end_count = 0;
    for (int step = 0; step < 8; ++step) {
        for (const auto &event : scene->step()) {
            if (!event.touching) {
                STAR_CHECK(event.first == *floor && event.second == *ball);
                ++end_count;
            }
        }
    }
    STAR_CHECK(end_count == 1);
}

STAR_TEST(physics2dFiltersRaysAndRejectsDestroyedHandles) {
    auto scene = PhysicsScene::create({});
    STAR_CHECK(scene);
    BodyDescriptor near_desc;
    near_desc.category_bits = 1;
    auto near_body = scene->createBody(near_desc);
    STAR_CHECK(near_body);
    BodyDescriptor far_desc;
    far_desc.position = {3.0F, 0.0F};
    far_desc.category_bits = 2;
    far_desc.user_data = 67;
    auto far_body = scene->createBody(far_desc);
    STAR_CHECK(far_body);

    constexpr star::math::Vec2 start{-2.0F, 0.0F};
    constexpr star::math::Vec2 translation{7.0F, 0.0F};
    const auto closest = scene->raycast(start, translation);
    STAR_CHECK(closest && closest->body == *near_body && closest->normal.x < -0.99F);
    const auto filtered = scene->raycast(start, translation, 2);
    STAR_CHECK(filtered && filtered->body == *far_body && filtered->user_data == 67);
    STAR_CHECK(filtered->fraction > closest->fraction);
    const auto ignored = scene->raycast(start, translation, UINT32_MAX, *near_body);
    STAR_CHECK(ignored && ignored->body == *far_body);

    STAR_CHECK(scene->destroyBody(*near_body));
    STAR_CHECK(!scene->readBody(*near_body) && !scene->setVelocity(*near_body, {}));
    STAR_CHECK(!scene->raycast(start, translation, 1));
    const auto replacement = scene->createBody(near_desc);
    STAR_CHECK(replacement && *replacement != *near_body);
    STAR_CHECK(!scene->destroyBody(*near_body));
}

STAR_TEST(physics2dMovesKinematicBodiesAndCleansWorldsWithLiveBodies) {
    STAR_CHECK(!PhysicsScene::create({0.0F, std::numeric_limits<float>::infinity()}));
    for (int run = 0; run < 3; ++run) {
        auto scene = PhysicsScene::create();
        STAR_CHECK(scene);
        BodyDescriptor descriptor;
        descriptor.motion = MotionType::Kinematic;
        descriptor.collider = CircleCollider{-1.0F, {}};
        STAR_CHECK(!scene->createBody(descriptor));
        descriptor.collider = BoxCollider{};
        const auto body = scene->createBody(descriptor);
        STAR_CHECK(body && scene->setVelocity(*body, {3.0F, 0.0F}));
        for (int step = 0; step < 60; ++step) {
            static_cast<void>(scene->step());
        }
        const auto state = scene->readBody(*body);
        STAR_CHECK(state && std::abs(state->position.x - 3.0F) < 0.01F && std::abs(state->position.y) < 0.01F);
    }
}

STAR_TEST(physics3dDropsABodyThenUsesItsMassForAnImpulse) {
    auto scene = p3::PhysicsScene::create();
    STAR_CHECK(scene);
    p3::BodyDescriptor floor_desc;
    floor_desc.collider = p3::BoxCollider{{8.0F, 0.5F, 8.0F}};
    floor_desc.position = {0.0F, -0.5F, 0.0F};
    floor_desc.user_data = 100;
    const auto floor = scene->createBody(floor_desc);
    STAR_CHECK(floor);

    p3::BodyDescriptor ball_desc;
    ball_desc.motion = p3::MotionType::Dynamic;
    ball_desc.collider = p3::SphereCollider{};
    ball_desc.position = {0.0F, 4.0F, 0.0F};
    ball_desc.mass = 2.0F;
    ball_desc.allow_sleep = false;
    ball_desc.user_data = 200;
    const auto ball = scene->createBody(ball_desc);
    STAR_CHECK(ball);
    int begin_count = 0;
    for (int step = 0; step < 120; ++step) {
        const auto events = scene->step();
        STAR_CHECK(events);
        for (const auto &event : *events) {
            if (event.touching) {
                STAR_CHECK(event.first == *floor && event.second == *ball);
                STAR_CHECK(event.first_user_data == 100 && event.second_user_data == 200);
                ++begin_count;
            }
        }
    }
    STAR_CHECK(begin_count == 1);
    const auto settled = scene->readBody(*ball);
    STAR_CHECK(settled && std::abs(settled->position.y - 0.5F) < 0.05F);
    STAR_CHECK(scene->applyImpulse(*ball, {0.0F, 10.0F, 0.0F}));
    const auto launched = scene->readBody(*ball);
    STAR_CHECK(launched && std::abs(launched->velocity.y - 5.0F) < 0.01F);
    int end_count = 0;
    for (int step = 0; step < 8; ++step) {
        const auto events = scene->step();
        STAR_CHECK(events);
        for (const auto &event : *events) {
            if (!event.touching) {
                STAR_CHECK(event.first == *floor && event.second == *ball);
                ++end_count;
            }
        }
    }
    STAR_CHECK(end_count == 1);
}

STAR_TEST(physics3dQueriesPrimitiveShapesAndCleansMultipleWorlds) {
    auto scene = p3::PhysicsScene::create({});
    auto other = p3::PhysicsScene::create();
    STAR_CHECK(scene && other);
    p3::BodyDescriptor descriptor;
    descriptor.collider = p3::CylinderCollider{};
    const auto cylinder = scene->createBody(descriptor);
    STAR_CHECK(cylinder);
    descriptor.collider = p3::CapsuleCollider{};
    descriptor.position = {3.0F, 0.0F, 0.0F};
    descriptor.user_data = 9;
    const auto capsule = scene->createBody(descriptor);
    STAR_CHECK(capsule);
    constexpr star::math::Vec3 start{-2.0F, 0.0F, 0.0F};
    constexpr star::math::Vec3 direction{8.0F, 0.0F, 0.0F};
    auto hit = scene->raycast(start, direction);
    STAR_CHECK(hit && hit->body == *cylinder && hit->normal.x < -0.99F);
    hit = scene->raycast(start, direction, *cylinder);
    STAR_CHECK(hit && hit->body == *capsule && hit->user_data == 9);
    STAR_CHECK(scene->destroyBody(*cylinder) && !scene->readBody(*cylinder));
    STAR_CHECK(!scene->setVelocity(*cylinder, {}));

    descriptor.collider = p3::SphereCollider{-1.0F};
    STAR_CHECK(!other->createBody(descriptor));
    descriptor.collider = p3::SphereCollider{};
    descriptor.motion = p3::MotionType::Dynamic;
    for (int index = 0; index < 32; ++index) {
        descriptor.position = {2.0F * static_cast<float>(index), 4.0F, 0.0F};
        STAR_CHECK(other->createBody(descriptor));
    }
    STAR_CHECK(other->step());
}

} // namespace
