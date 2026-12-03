#pragma once

#include "core/guid.hpp"
#include "core/math.hpp"
#include "editor-ui/imgui_layer.hpp"

#include <filesystem>
#include <future>
#include <memory>
#include <span>
#include <string>

namespace star::asset_pipeline {
struct ConvexDecompositionSettings;
}

namespace star::editor {

struct SceneModelInstance {
    Guid model;
    math::Mat4 clip_from_model;
};

struct SceneModelAsset {
    Guid guid;
    std::filesystem::path source;
};

inline constexpr char k_scene_model_payload[] = "STAR_SCENE_MODEL";

class SceneModels final {
  public:
    SceneModels(rhi::Device &device, const std::filesystem::path &shader_directory);
    ~SceneModels();
    SceneModels(const SceneModels &) = delete;
    SceneModels &operator=(const SceneModels &) = delete;

    [[nodiscard]] bool isReady() const noexcept;
    void setProjectRoot(const std::filesystem::path &root);
    void refresh();
    [[nodiscard]] std::span<const SceneModelAsset> getModelAssets();
#if defined(STAR_EDITOR_MODEL_IMPORT)
    [[nodiscard]] std::future<std::string> bakeCollider(Guid guid,
                                                       const asset_pipeline::ConvexDecompositionSettings &settings);
#endif
    void draw(rhi::CommandList &commands, std::span<const SceneModelInstance> instances);

  private:
    struct Impl;
    std::unique_ptr<Impl> m_impl;
};

} // namespace star::editor
