#pragma once

#include "scene/scene.hpp"

namespace star {

class AssetManager;

struct SceneAnimationAccess {
    static std::expected<void, SceneError> reset(Scene &scene) noexcept;
    static std::expected<void, SceneError> update(Scene &scene, AssetManager *assets, float delta,
                                                  bool playing) noexcept;
};

} // namespace star
