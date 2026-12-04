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

STAR_TEST(physics3dCharacterWalksPushesAndJumps) {
    auto scene = p3::PhysicsScene::create();
    STAR_CHECK(scene);
    p3::BodyDescriptor floor;
    floor.collider = p3::BoxCollider{{20.0F, 0.5F, 4.0F}};
    floor.position = {0.0F, -0.5F, 0.0F};
    STAR_CHECK(scene->createBody(floor));

    p3::BodyDescriptor box;
    box.motion = p3::MotionType::Dynamic;
    box.position = {2.0F, 0.52F, 0.0F};
    box.mass = 5.0F;
    const auto crate = scene->createBody(box);
    STAR_CHECK(crate);

    p3::CharacterDescriptor descriptor;
    descriptor.position = {0.0F, 0.2F, 0.0F};
    descriptor.push_strength = 500.0F;
    const auto player = scene->createCharacter(descriptor);
    STAR_CHECK(player);
    for (int step = 0; step < 30; ++step) {
        STAR_CHECK(scene->step());
    }
    const auto grounded = scene->readCharacter(*player);
    STAR_CHECK(grounded && grounded->grounded);
    STAR_CHECK(scene->moveCharacter(*player, {3.0F, 0.0F}));
    for (int step = 0; step < 90; ++step) {
        STAR_CHECK(scene->step());
    }
    const auto pushed = scene->readBody(*crate);
    const auto walked = scene->readCharacter(*player);
    STAR_CHECK(pushed && pushed->position.x > 2.5F);
    STAR_CHECK(walked && walked->grounded && walked->position.x > 1.5F);

    STAR_CHECK(scene->moveCharacter(*player, {}, 5.0F));
    for (int step = 0; step < 8; ++step) {
        STAR_CHECK(scene->step());
    }
    const auto jumped = scene->readCharacter(*player);
    STAR_CHECK(jumped && !jumped->grounded && jumped->position.y > walked->position.y + 0.3F);
    STAR_CHECK(scene->destroyCharacter(*player) && !scene->readCharacter(*player));
    STAR_CHECK(!scene->moveCharacter(*player, {}));
}

STAR_TEST(physics3dJointsConstrainBodiesAndExpireWithTheirBodies) {
    auto scene = p3::PhysicsScene::create();
    STAR_CHECK(scene);
    p3::BodyDescriptor descriptor;
    descriptor.position = {0.0F, 5.0F, 0.0F};
    const auto first = scene->createBody(descriptor);
    descriptor.motion = p3::MotionType::Dynamic;
    descriptor.position = {0.0F, 3.0F, 0.0F};
    const auto second = scene->createBody(descriptor);
    STAR_CHECK(first && second);
    const auto fixed = scene->createJoint({*first, *second, p3::FixedJoint{}});
    STAR_CHECK(fixed);

    descriptor.motion = p3::MotionType::Static;
    descriptor.position = {4.0F, 5.0F, 0.0F};
    const auto pin = scene->createBody(descriptor);
    descriptor.motion = p3::MotionType::Dynamic;
    descriptor.position = {4.0F, 3.0F, 0.0F};
    const auto pendulum = scene->createBody(descriptor);
    STAR_CHECK(pin && pendulum);
    const auto hinge = scene->createJoint({*pin, *pendulum, p3::HingeJoint{{4.0F, 4.0F, 0.0F}, {0.0F, 0.0F, 1.0F}}});
    STAR_CHECK(hinge);

    descriptor.motion = p3::MotionType::Static;
    descriptor.position = {8.0F, 5.0F, 0.0F};
    const auto anchor = scene->createBody(descriptor);
    descriptor.motion = p3::MotionType::Dynamic;
    descriptor.position.y = 3.0F;
    const auto weight = scene->createBody(descriptor);
    STAR_CHECK(anchor && weight);
    const auto tether =
        scene->createJoint({*anchor, *weight, p3::DistanceJoint{{8.0F, 5.0F, 0.0F}, descriptor.position, 1.0F, 2.0F}});
    STAR_CHECK(tether);
    STAR_CHECK(!scene->createJoint({*pin, *pin, p3::FixedJoint{}}));

    for (int step = 0; step < 60; ++step) {
        STAR_CHECK(scene->step());
    }
    for (const auto body : {*second, *pendulum, *weight}) {
        const auto state = scene->readBody(body);
        STAR_CHECK(state && std::abs(state->position.y - 3.0F) < 0.05F);
    }
    STAR_CHECK(scene->destroyBody(*first) && !scene->destroyJoint(*fixed));
    STAR_CHECK(scene->destroyJoint(*hinge));
    STAR_CHECK(scene->applyImpulse(*second, {0.0F, -1.0F, 0.0F}));
    for (int step = 0; step < 20; ++step) {
        STAR_CHECK(scene->step());
    }
    const auto falling = scene->readBody(*second);
    STAR_CHECK(falling && falling->position.y < 2.5F);
}

STAR_TEST(physics3dCompoundConvexContactsAreReportedOncePerBodyPair) {
    auto scene = p3::PhysicsScene::create();
    STAR_CHECK(scene);
    p3::BodyDescriptor floor;
    floor.collider = p3::BoxCollider{{5.0F, 0.5F, 5.0F}};
    floor.position = {0.0F, -0.5F, 0.0F};
    const auto floor_handle = scene->createBody(floor);
    STAR_CHECK(floor_handle);
    p3::CompoundConvexCollider compound;
    for (float center : {-0.6F, 0.6F}) {
        auto &points = compound.parts.emplace_back().points;
        for (const float x : {-0.4F, 0.4F}) {
            for (const float y : {-0.4F, 0.4F}) {
                for (const float z : {-0.4F, 0.4F}) {
                    points.push_back({center + x, y, z});
                }
            }
        }
    }
    p3::BodyDescriptor descriptor;
    descriptor.motion = p3::MotionType::Dynamic;
    descriptor.position = {0.0F, 2.0F, 0.0F};
    descriptor.collider = compound;
    descriptor.allow_sleep = false;
    const auto body = scene->createBody(descriptor);
    STAR_CHECK(body);
    descriptor.position.x = 3.0F;
    compound.parts.back().points.resize(3);
    descriptor.collider = std::move(compound);
    STAR_CHECK(!scene->createBody(descriptor));
    int starts = 0;
    for (int frame = 0; frame < 120; ++frame) {
        const auto events = scene->step();
        STAR_CHECK(events);
        for (const auto &event : *events) {
            STAR_CHECK(event.first == *floor_handle && event.second == *body);
            if (event.touching) {
                ++starts;
            }
        }
    }
    STAR_CHECK(starts == 1);
    const auto state = scene->readBody(*body);
    STAR_CHECK(state && std::abs(state->position.y - 0.4F) < 0.05F);
    STAR_CHECK(scene->destroyBody(*body));
    const auto events = scene->step();
    STAR_CHECK(events && events->empty());
}

STAR_TEST(physics2dAcceptsCapsulePolygonAndChainShapes) {
    auto scene = PhysicsScene::create({});
    STAR_CHECK(scene);
    BodyDescriptor descriptor;
    descriptor.collider = CapsuleCollider{0.5F, 0.25F, {}};
    descriptor.position = {-4.0F, 0.0F};
    const auto capsule = scene->createBody(descriptor);
    STAR_CHECK(capsule);

    descriptor.position = {-1.0F, 0.0F};
    descriptor.collider = PolygonCollider{{{0.0F, 0.0F}, {1.0F, 0.0F}, {1.0F, 1.0F}, {0.0F, 1.0F}}, {}, 0.0F};
    const auto polygon = scene->createBody(descriptor);
    STAR_CHECK(polygon);

    descriptor.position = {2.0F, 0.0F};
    descriptor.collider = ChainCollider{{{0.0F, 0.0F}, {2.0F, 0.0F}, {2.0F, 2.0F}, {0.0F, 2.0F}}, false};
    const auto chain = scene->createBody(descriptor);
    STAR_CHECK(chain);

    descriptor.position = {6.0F, 0.0F};
    descriptor.collider = ChainCollider{{{0.0F, 0.0F}, {2.0F, 0.0F}}, false};
    const auto segment = scene->createBody(descriptor);
    STAR_CHECK(segment);

    descriptor.collider = PolygonCollider{{{0.0F, 0.0F}, {1.0F, 0.0F}}, {}, 0.0F};
    STAR_CHECK(!scene->createBody(descriptor));
    descriptor.collider = PolygonCollider{{{0.0F, 0.0F}, {1.0F, 0.0F}, {0.0F, 1.0F}, {1.0F, 1.0F}}, {}, 0.0F};
    STAR_CHECK(!scene->createBody(descriptor));
    descriptor.collider = ChainCollider{{{0.0F, 0.0F}}, false};
    STAR_CHECK(!scene->createBody(descriptor));

    const auto hit = scene->raycast({-6.0F, 0.0F}, {10.0F, 0.0F});
    STAR_CHECK(hit && hit->body == *capsule);
    const auto polygon_hit = scene->raycast({-3.0F, 0.5F}, {10.0F, 0.0F});
    STAR_CHECK(polygon_hit && polygon_hit->body == *polygon);
}

STAR_TEST(physics2dJointsConstrainBodiesAndExpireWithTheirBodies) {
    auto scene = PhysicsScene::create();
    STAR_CHECK(scene);
    BodyDescriptor descriptor;
    descriptor.position = {0.0F, 5.0F};
    const auto anchor = scene->createBody(descriptor);
    descriptor.motion = MotionType::Dynamic;
    descriptor.position = {0.0F, 3.0F};
    const auto weight = scene->createBody(descriptor);
    STAR_CHECK(anchor && weight);
    const auto distance = scene->createJoint({*anchor, *weight, DistanceJoint{{0.0F, 5.0F}, {0.0F, 3.0F}, 1.0F, 2.0F}});
    STAR_CHECK(distance);

    descriptor.motion = MotionType::Static;
    descriptor.position = {6.0F, 5.0F};
    const auto pin = scene->createBody(descriptor);
    descriptor.motion = MotionType::Dynamic;
    descriptor.position = {6.0F, 3.0F};
    const auto pendulum = scene->createBody(descriptor);
    STAR_CHECK(pin && pendulum);
    const auto revolute = scene->createJoint({*pin, *pendulum, RevoluteJoint{{6.0F, 4.0F}}});
    STAR_CHECK(revolute);

    descriptor.motion = MotionType::Static;
    descriptor.position = {12.0F, 5.0F};
    const auto rail = scene->createBody(descriptor);
    descriptor.motion = MotionType::Dynamic;
    descriptor.position = {12.0F, 3.0F};
    const auto slider = scene->createBody(descriptor);
    STAR_CHECK(rail && slider);
    PrismaticJoint prismatic_constraint;
    prismatic_constraint.anchor = {12.0F, 3.0F};
    prismatic_constraint.axis = {0.0F, 1.0F};
    prismatic_constraint.enable_limit = true;
    prismatic_constraint.lower_translation = -1.0F;
    prismatic_constraint.upper_translation = 1.0F;
    const auto prismatic = scene->createJoint({*rail, *slider, prismatic_constraint});
    STAR_CHECK(prismatic);

    descriptor.motion = MotionType::Static;
    descriptor.position = {18.0F, 5.0F};
    const auto welded_base = scene->createBody(descriptor);
    descriptor.motion = MotionType::Dynamic;
    descriptor.position = {18.0F, 3.0F};
    const auto welded = scene->createBody(descriptor);
    STAR_CHECK(welded_base && welded);
    const auto weld = scene->createJoint({*welded_base, *welded, WeldJoint{{18.0F, 4.0F}}});
    STAR_CHECK(weld);
    STAR_CHECK(!scene->createJoint({*pin, *pin, WeldJoint{}}));

    for (int step = 0; step < 60; ++step) {
        static_cast<void>(scene->step());
    }
    for (const auto body : {*weight, *pendulum, *slider, *welded}) {
        const auto state = scene->readBody(body);
        STAR_CHECK(state && state->position.y > 1.5F);
    }
    STAR_CHECK(scene->destroyBody(*anchor) && !scene->destroyJoint(*distance));
    STAR_CHECK(scene->destroyJoint(*revolute) && scene->destroyJoint(*prismatic) && scene->destroyJoint(*weld));
}

STAR_TEST(physics2dCharacterWalksOnGroundAndJumps) {
    auto scene = PhysicsScene::create();
    STAR_CHECK(scene);
    BodyDescriptor floor;
    floor.collider = BoxCollider{{20.0F, 0.5F}, {}};
    floor.position = {0.0F, -0.5F};
    STAR_CHECK(scene->createBody(floor));

    CharacterDescriptor descriptor;
    descriptor.position = {0.0F, 0.1F};
    const auto player = scene->createCharacter(descriptor);
    STAR_CHECK(player);
    for (int step = 0; step < 30; ++step) {
        static_cast<void>(scene->step());
    }
    const auto grounded = scene->readCharacter(*player);
    STAR_CHECK(grounded && grounded->grounded);
    STAR_CHECK(std::abs(grounded->position.y) < 0.05F);

    STAR_CHECK(scene->moveCharacter(*player, {3.0F, 0.0F}));
    for (int step = 0; step < 60; ++step) {
        static_cast<void>(scene->step());
    }
    const auto walked = scene->readCharacter(*player);
    STAR_CHECK(walked && walked->grounded && walked->position.x > 1.5F);

    STAR_CHECK(scene->moveCharacter(*player, {}, 5.0F));
    for (int step = 0; step < 8; ++step) {
        static_cast<void>(scene->step());
    }
    const auto jumped = scene->readCharacter(*player);
    STAR_CHECK(jumped && !jumped->grounded && jumped->position.y > walked->position.y + 0.3F);
    STAR_CHECK(scene->destroyCharacter(*player) && !scene->readCharacter(*player));
    STAR_CHECK(!scene->moveCharacter(*player, {}));
}

} // namespace
