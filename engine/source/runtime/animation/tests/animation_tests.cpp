#include "test_support.hpp"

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

} // namespace
