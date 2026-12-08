#include "test_support.hpp"

#include "animation/skeletal_animation.hpp"
#include "asset-pipeline/skeletal_cook.hpp"

#include <array>
#include <cmath>

namespace {

using namespace star;

const std::array rig{
    SourceJoint{"root", -1, {}},
    SourceJoint{"left", 0, {.translation = {1.0F, 0.0F, 0.0F}, .rotation = {}}},
    SourceJoint{"right", 0, {.translation = {-1.0F, 0.0F, 0.0F}, .rotation = {}}},
    SourceJoint{"finger", 1, {.translation = {0.0F, 1.0F, 0.0F}, .rotation = {}}},
};

SourceAnimation slide() {
    SourceAnimation slide{"slide", 2.0F, std::vector<SourceJointTrack>(rig.size())};
    slide.tracks[0].translations = {{0.0F, {}}, {2.0F, {4.0F, 0.0F, 0.0F}}};
    return slide;
}

bool near(float value, float expected) { return std::abs(value - expected) < 0.01F; }

STAR_TEST(skeletalAnimationCooksRemapsAndSamples) {
    const auto clip_source = slide();
    const auto cooked = cookSkeletalAnimation(rig, std::span(&clip_source, 1));
    STAR_CHECK(cooked && cooked->clips.size() == 1);
    const auto skeleton = Skeleton::load(cooked->skeleton);
    const auto clip = AnimationClip::load(cooked->clips.front());
    STAR_CHECK(skeleton && clip && clip->duration() == 2.0F);
    STAR_CHECK(skeleton->jointCount() == 4 && skeleton->jointName(2) == "finger" && skeleton->jointParent(2) == 1);
    STAR_CHECK(cooked->joint_remap[2] == 3 && cooked->joint_remap[3] == 2);
    SkeletalPlayer player(*skeleton);
    const std::array layer{SkeletalLayer{&*clip, 1.0F, 1.0F, {}}};
    const auto pose = player.sample(layer);
    STAR_CHECK(pose && near((*pose)[0].columns[3].x, 2.0F) && near((*pose)[2].columns[3].x, 3.0F));
    STAR_CHECK(near((*pose)[2].columns[3].y, 1.0F));
    const auto rest = player.sample({});
    STAR_CHECK(rest && near((*rest)[0].columns[3].x, 0.0F));
    STAR_CHECK(near((*rest)[3].columns[3].x, -1.0F));
}

STAR_TEST(skeletalAnimationBlendsWithMasksAndAdditiveLayers) {
    auto additive_source = slide();
    additive_source.additive = true;
    const std::array source{slide(), additive_source};
    const auto cooked = cookSkeletalAnimation(rig, source);
    STAR_CHECK(cooked);
    const auto skeleton = Skeleton::load(cooked->skeleton);
    const auto base = AnimationClip::load(cooked->clips[0]);
    const auto additive = AnimationClip::load(cooked->clips[1]);
    STAR_CHECK(skeleton && base && additive && additive->isAdditive());
    SkeletalPlayer player(*skeleton);
    const std::array<float, 4> root_only{1.0F, 0.0F, 0.0F, 0.0F};
    const std::array layers{SkeletalLayer{&*base, 2.0F, 0.5F, root_only}, SkeletalLayer{&*base, 0.0F, 0.5F, {}},
                            SkeletalLayer{&*additive, 2.0F, 0.5F, root_only}};
    const auto pose = player.sample(layers);
    STAR_CHECK(pose && near((*pose)[0].columns[3].x, 4.0F) && near((*pose)[2].columns[3].x, 5.0F));
}

STAR_TEST(skeletalAnimationRejectsCorruptionAndWrongSkeleton) {
    const auto clip_source = slide();
    const auto cooked = cookSkeletalAnimation(rig, std::span(&clip_source, 1));
    STAR_CHECK(cooked);
    auto corrupt = cooked->clips.front();
    corrupt.pop_back();
    STAR_CHECK(!AnimationClip::load(corrupt));
    corrupt = cooked->clips.front();
    corrupt[2] = std::byte{'D'};
    STAR_CHECK(!AnimationClip::load(corrupt));
    auto other_rig = rig;
    other_rig[1].name = "alternate";
    const auto other = cookSkeletalAnimation(other_rig, {});
    STAR_CHECK(other);
    const auto skeleton = Skeleton::load(other->skeleton);
    const auto clip = AnimationClip::load(cooked->clips.front());
    STAR_CHECK(skeleton && clip);
    SkeletalPlayer player(*skeleton);
    const std::array layers{SkeletalLayer{&*clip, 0.0F, 1.0F, {}}};
    const auto result = player.sample(layers);
    STAR_CHECK(!result && result.error() == SkeletalError::IncompatibleSkeleton);
}

STAR_TEST(skeletalAnimationExtractsRootTranslationAcrossLoops) {
    const auto source = slide();
    const auto cooked = cookSkeletalAnimation(rig, std::span(&source, 1));
    STAR_CHECK(cooked);
    const auto skeleton = Skeleton::load(cooked->skeleton);
    const auto clip = AnimationClip::load(cooked->clips.front());
    STAR_CHECK(skeleton && clip);
    SkeletalPlayer player(*skeleton);
    const auto delta = player.rootTranslation(*clip, 0, 1.5, 4.5, true);
    STAR_CHECK(delta && near(delta->x, 6.0F));
    const auto once = player.rootTranslation(*clip, 0, 1.5, 4.5, false);
    STAR_CHECK(once && near(once->x, 1.0F));
}

STAR_TEST(skeletalAnimationSolvesDirectTwoBoneChain) {
    const auto cooked = cookSkeletalAnimation(rig, {});
    STAR_CHECK(cooked);
    const auto skeleton = Skeleton::load(cooked->skeleton);
    STAR_CHECK(skeleton);
    SkeletalPlayer player(*skeleton);
    const TwoBoneConstraint constraint{0, 1, 2, {1.0F, 0.5F, 0.0F}, {0.0F, 1.0F, 0.0F}};
    const auto pose = player.sample({}, std::span(&constraint, 1));
    STAR_CHECK(pose && near((*pose)[2].columns[3].x, 1.0F) && near((*pose)[2].columns[3].y, 0.5F));
    auto invalid = constraint;
    invalid.end = 3;
    STAR_CHECK(!player.sample({}, std::span(&invalid, 1)));
}

} // namespace
