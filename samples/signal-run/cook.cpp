#include "asset-pipeline/skeletal_cook.hpp"

#include <array>
#include <filesystem>
#include <fstream>
#include <iostream>

namespace {
using namespace star;

void write(const std::filesystem::path &path, std::span<const std::byte> bytes) {
    std::ofstream stream(path, std::ios::binary | std::ios::trunc);
    stream.write(reinterpret_cast<const char *>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
    stream.close();
    if (!stream) {
        throw std::runtime_error("Cannot write " + path.string());
    }
}

math::Quat rotate(float radians) { return math::Quat::fromAxisAngle({0.0F, 0.0F, 1.0F}, radians); }

SourceJoint child(std::string name, std::int16_t parent, math::Vec3 offset) {
    return {std::move(name), parent, {offset, {}, {1, 1, 1}}};
}
} // namespace

int main(int argc, char **argv) {
    if (argc != 2) {
        return 1;
    }
    try {
        const std::array joints{
            child("root", -1, {}),
            child("torso", 0, {0, 0.30F, 0}),
            child("head", 1, {0, 0.36F, 0}),
            child("front-arm", 1, {0.09F, 0.21F, 0}),
            child("front-hand", 3, {0, -0.27F, 0}),
            child("back-arm", 1, {-0.09F, 0.21F, 0}),
            child("back-hand", 5, {0, -0.27F, 0}),
            child("front-leg", 0, {0.10F, 0, 0}),
            child("front-knee", 7, {0, -0.32F, 0}),
            child("front-foot", 8, {0, -0.27F, 0}),
            child("back-leg", 0, {-0.10F, 0, 0}),
            child("back-knee", 10, {0, -0.32F, 0}),
            child("back-foot", 11, {0, -0.27F, 0}),
        };
        std::array clips{SourceAnimation{"idle", 1.0F, std::vector<SourceJointTrack>(joints.size())},
                         SourceAnimation{"walk", 1.0F, std::vector<SourceJointTrack>(joints.size())}};
        clips[0].tracks[1].translations = {{0.0F, {0, 0.30F, 0}}, {0.5F, {0, 0.33F, 0}}, {1.0F, {0, 0.30F, 0}}};
        clips[1].tracks[0].translations = {{0.0F, {}}, {1.0F, {2.4F, 0, 0}}};
        for (const auto index : {3U, 5U, 7U, 10U}) {
            const auto angle = index == 3 || index == 10 ? 0.58F : -0.58F;
            clips[1].tracks[index].rotations = {{0, rotate(angle)}, {0.5F, rotate(-angle)}, {1, rotate(angle)}};
        }
        for (const auto index : {8U, 11U}) {
            const auto bending = index == 8 ? -0.65F : -0.10F;
            const auto straight = index == 8 ? -0.10F : -0.65F;
            clips[1].tracks[index].rotations = {{0, rotate(bending)}, {0.5F, rotate(straight)}, {1, rotate(bending)}};
        }
        const auto cooked = cookSkeletalAnimation(joints, clips);
        if (!cooked) {
            throw std::runtime_error("Cannot cook showcase runner");
        }
        const std::filesystem::path out(argv[1]);
        write(out / "runner.ssk", cooked->skeleton);
        write(out / "idle.san", cooked->clips[0]);
        write(out / "walk.san", cooked->clips[1]);
        return 0;
    } catch (const std::exception &error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
