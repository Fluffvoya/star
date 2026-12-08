#include "test_support.hpp"

#include "animation/animation_graph.hpp"
#include "animation/sprite_animation.hpp"

namespace {

using namespace star;
using namespace std::chrono_literals;

const auto atlas = *Guid::parse("1234567890abcdef1234567890abcdef");

STAR_TEST(spriteAnimationArchiveRoundTripsAndRejectsZeroDuration) {
    const SpriteAnimation clip{atlas, SpriteLoopMode::Loop, {{"step", 100ms, "footfall"}, {"lift", 250ms, {}}}};
    const auto document = writeSpriteAnimation(clip);
    STAR_CHECK(document);
    const auto yaml = serialization::writeYaml(*document);
    STAR_CHECK(yaml);
    const auto parsed = serialization::readYaml(*yaml);
    STAR_CHECK(parsed && readSpriteAnimation(*parsed) == clip);
    const auto binary = serialization::writeBinary(*document);
    STAR_CHECK(binary);
    const auto cooked = serialization::readBinary(*binary);
    STAR_CHECK(cooked && readSpriteAnimation(*cooked) == clip);

    auto broken = clip;
    broken.frames[0].duration = 0ms;
    STAR_CHECK(!writeSpriteAnimation(broken));
    STAR_CHECK(!SpriteAnimator::create(broken));
}

STAR_TEST(spriteAnimatorCrossesFrameAndLoopBoundariesInOrder) {
    auto animator = SpriteAnimator::create(
        {atlas, SpriteLoopMode::Loop, {{"a", 100ms, "start"}, {"b", 200ms, "land"}, {"c", 100ms, {}}}});
    STAR_CHECK(animator);
    const auto first = animator->advance(99ms + 999us);
    STAR_CHECK(first && first->events == std::vector<std::size_t>{0});
    STAR_CHECK(animator->frame().region == "a");
    const auto next = animator->advance(1us);
    STAR_CHECK(next && next->events == std::vector<std::size_t>{1});
    STAR_CHECK(animator->frame().region == "b");
    const auto loops = animator->advance(700ms);
    const std::vector<std::size_t> expected{0, 1, 0};
    STAR_CHECK(loops && loops->events == expected);
    STAR_CHECK(animator->frame().region == "a");

    const auto too_many = animator->advance(std::chrono::microseconds::max());
    STAR_CHECK(!too_many && too_many.error() == SpriteAnimationError::EventLimit);
    STAR_CHECK(animator->frame().region == "a");
    STAR_CHECK(animator->advance(100ms) && animator->frame().region == "b");
}

STAR_TEST(spriteAnimatorHoldsLastFrameAndRestarts) {
    auto animator = SpriteAnimator::create({atlas, SpriteLoopMode::Once, {{"a", 100ms, {}}, {"b", 100ms, "end"}}});
    STAR_CHECK(animator);
    STAR_CHECK(!animator->advance(-1us));
    const auto last = animator->advance(std::chrono::microseconds::max());
    STAR_CHECK(last && last->events == std::vector<std::size_t>{1});
    STAR_CHECK(animator->finished() && animator->frame().region == "b");
    const auto after = animator->advance(1s);
    STAR_CHECK(after && after->events.empty());
    animator->restart();
    STAR_CHECK(!animator->finished() && animator->frame().region == "a");

    auto silent = SpriteAnimator::create({atlas, SpriteLoopMode::Loop, {{"a", 100ms, {}}, {"b", 100ms, {}}}});
    STAR_CHECK(silent);
    STAR_CHECK(silent->advance(8000100ms) && silent->frame().region == "b");
}

STAR_TEST(animationGraphInterruptsWithContinuousWeightsAndConsumesTriggers) {
    using enum AnimationComparison;
    auto player = AnimationGraphPlayer::create({{"idle", "walk", "jump"},
                                                0,
                                                {false, AnimationTrigger{}},
                                                {{0, 1, 1.0F, true, {{0, Equal, true}}},
                                                 {1, 2, 1.0F, false, {{1, Equal, AnimationTrigger{true}}}},
                                                 {2, 1, 0.0F, false, {}}}});
    STAR_CHECK(player && player->setParameter(0, true));
    const auto first = player->advance(0.25F);
    STAR_CHECK(first && (*first)[0].weight == 0.75F && (*first)[1].weight == 0.25F);
    STAR_CHECK(player->setParameter(1, AnimationTrigger{true}));
    const auto interrupt = player->advance(0.0F);
    STAR_CHECK(interrupt && player->state() == 2 && (*interrupt)[0].weight == 0.75F && (*interrupt)[1].weight == 0.25F);
    const auto complete = player->advance(1.0F);
    STAR_CHECK(complete && (*complete)[2].weight == 1.0F);
    STAR_CHECK(player->advance(0.0F) && player->state() == 1);
    STAR_CHECK(player->advance(0.0F) && player->state() == 1);
}

STAR_TEST(animationBlendSpacesClampAndUseRectangularGrid) {
    constexpr std::array x{-1.0F, 1.0F};
    constexpr std::array y{0.0F, 2.0F};
    const auto middle = evaluateBlendSpace(x, 0.0F);
    STAR_CHECK(middle && middle->count == 2 && middle->samples[0].weight == 0.5F);
    const auto square = evaluateBlendSpace(x, y, {0.0F, 1.0F});
    STAR_CHECK(square && square->count == 4 && square->samples[3].index == 3 && square->samples[3].weight == 0.25F);
    const auto clamped = evaluateBlendSpace(x, y, {-2.0F, 9.0F});
    STAR_CHECK(clamped && clamped->count == 1 && clamped->samples[0].index == 2);
}

STAR_TEST(animationEventsRespectLoopAndBoundaryOrder) {
    const std::array events{AnimationEvent{0.0, "start"}, AnimationEvent{0.5, "middle"}};
    const auto first = collectAnimationEvents(events, 1.0, -1.0, 0.5, true);
    const std::vector<std::size_t> both{0, 1};
    STAR_CHECK(first && *first == both);
    const auto loop = collectAnimationEvents(events, 1.0, 0.5, 1.5, true);
    STAR_CHECK(loop && *loop == both);
    const auto once = collectAnimationEvents(events, 1.0, 0.5, 1.5, false);
    STAR_CHECK(once && once->empty());
}

} // namespace
