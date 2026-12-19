#pragma once

#include "core/math.hpp"
#include "editor-ui/editor_shell.hpp"
#include "scene/components.hpp"
#include "scene_models.hpp"

#include <imgui.h>

#include <optional>
#include <vector>

namespace star::editor {

class EditorDocument;

class SceneViewport final {
  public:
    SceneViewport(rhi::Device &device, ImGuiLayer &layer);
    ~SceneViewport();
    SceneViewport(const SceneViewport &) = delete;
    SceneViewport &operator=(const SceneViewport &) = delete;

    [[nodiscard]] std::expected<void, UiError> initialize(const std::filesystem::path &shader_directory);
    void setProjectRoot(const std::filesystem::path &root);
    void refreshAssets();
    [[nodiscard]] std::span<const SceneModelAsset> getModelAssets();
#if defined(STAR_EDITOR_MODEL_IMPORT)
    [[nodiscard]] std::future<std::string> bakeCollider(Guid guid,
                                                       const asset_pipeline::ConvexDecompositionSettings &settings);
#endif
    void draw(EditorDocument &document, float delta_seconds, bool game_view);
    void render(rhi::CommandList &commands);
    [[nodiscard]] EditorViewportTargets getTargets() const noexcept { return {m_target, m_depth}; }

  private:
    struct Vertex {
        math::Mat4::Vector4 position;
        std::array<float, 3> color;
    };
    struct CameraView {
        math::Vec3 eye;
        math::Vec3 forward;
        math::Vec3 right;
        math::Vec3 up;
        float fov;
        float near_plane;
        float far_plane;
    };
    struct TransformDrag {
        ObjectHandle object;
        math::Mat4 original;
        math::Mat4 preview;
        std::optional<Transform> local;
    };

    [[nodiscard]] bool resize(std::uint32_t width, std::uint32_t height);
    void releaseTarget();
    [[nodiscard]] math::Vec3 forward() const;
    [[nodiscard]] CameraView cameraView() const;
    [[nodiscard]] math::Mat4::Vector4 project(math::Vec3 point, float aspect) const;
    [[nodiscard]] math::Mat4 clipFromModel(const math::Mat4 &world, float aspect) const;
    void acceptModelDrop(EditorDocument &document, ImVec2 origin, ImVec2 size);
    [[nodiscard]] bool drawGizmo(EditorDocument &document, ImVec2 origin, ImVec2 size, bool hovered);
    void cancelGizmo();

    rhi::Device &m_device;
    ImGuiLayer &m_layer;
    rhi::ShaderModuleHandle m_vertex_shader;
    rhi::ShaderModuleHandle m_fragment_shader;
    rhi::PipelineLayoutHandle m_layout;
    rhi::GraphicsPipelineHandle m_pipeline;
    rhi::BufferHandle m_vertices;
    rhi::TextureHandle m_target;
    rhi::TextureHandle m_depth;
    rhi::TextureViewHandle m_view;
    std::uint64_t m_image_id = 0;
    std::uint32_t m_width = 0;
    std::uint32_t m_height = 0;
    bool m_draw_requested = false;
    bool m_draw_grid = true;
    std::unique_ptr<SceneModels> m_models;
    std::vector<SceneModelInstance> m_model_instances;
    bool m_looking = false;
    bool m_orthographic = false;
    bool m_local_gizmo = false;
    bool m_snap_gizmo = false;
    int m_gizmo_operation = 0;
    std::optional<TransformDrag> m_drag;
    std::optional<CameraView> m_game_camera;
    float m_ortho_height = 12.0F;
    float m_yaw = 0.6F;
    float m_pitch = -0.45F;
    math::Vec3 m_eye{6.0F, 5.0F, 9.0F};
};

} // namespace star::editor
