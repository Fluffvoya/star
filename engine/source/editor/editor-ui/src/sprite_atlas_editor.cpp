#include "sprite_atlas_editor.hpp"

#include "editor/file_io.hpp"
#include "platform/mapped_file.hpp"

#include <imgui.h>
#include <misc/cpp/imgui_stdlib.h>

#include <array>
#include <exception>

namespace star::editor {
namespace {

constexpr const char *k_shapes[]{"None", "Box", "Circle"};

} // namespace

void SpriteAtlasEditorPanel::open(const std::filesystem::path &path) {
    m_visible = m_focus = true;
    if (m_path == path && !m_model.getAtlas().pages.empty()) {
        return;
    }
    if (m_model.isDirty()) {
        m_status = "Save the current atlas before opening another";
        return;
    }
    try {
        const auto file = MappedFile::open(path);
        if (!file || file->getBytes().empty()) {
            m_status = "Cannot read " + path.string();
            return;
        }
        const auto bytes = file->getBytes();
        const auto opened = m_model.open({reinterpret_cast<const char *>(bytes.data()), bytes.size()});
        if (!opened) {
            m_status = opened.error().detail;
            return;
        }
        m_path = path;
        m_selected = m_model.regionCount() == 0 ? -1 : 0;
        m_status.clear();
    } catch (const std::exception &error) {
        m_status = error.what();
    }
}

bool SpriteAtlasEditorPanel::save() {
    if (!m_model.isDirty()) {
        return true;
    }
    try {
        const auto yaml = m_model.toYaml();
        if (!yaml) {
            m_status = yaml.error().detail;
            return false;
        }
        if (const auto written = writeEditorFile(m_path, *yaml); !written) {
            m_status = written.error().message;
            return false;
        }
        m_status = "Saved";
        return true;
    } catch (const std::exception &error) {
        m_status = error.what();
        return false;
    }
}

void SpriteAtlasEditorPanel::drawPages() {
    const auto &atlas = m_model.getAtlas();
    if (!ImGui::BeginTable("atlas-pages", 3, ImGuiTableFlags_Borders | ImGuiTableFlags_RowBg)) {
        return;
    }
    ImGui::TableSetupColumn("Page");
    ImGui::TableSetupColumn("Texture");
    ImGui::TableSetupColumn("Size");
    ImGui::TableHeadersRow();
    for (const auto &page : atlas.pages) {
        ImGui::TableNextRow();
        ImGui::TableNextColumn();
        ImGui::TextUnformatted(page.name.c_str());
        ImGui::TableNextColumn();
        ImGui::TextUnformatted(page.texture.toString().c_str());
        ImGui::TableNextColumn();
        ImGui::Text("%ux%u", page.width, page.height);
    }
    ImGui::EndTable();
}

void SpriteAtlasEditorPanel::drawSliceList() {
    const auto &atlas = m_model.getAtlas();
    ImGui::BeginChild("atlas-slices", {180.0F, 0.0F}, ImGuiChildFlags_Borders);
    for (int index = 0; index < static_cast<int>(atlas.regions.size()); ++index) {
        const auto &region = atlas.regions[static_cast<std::size_t>(index)];
        ImGui::PushID(index);
        if (ImGui::Selectable(region.name.c_str(), m_selected == index)) {
            m_selected = index;
        }
        ImGui::PopID();
    }
    ImGui::EndChild();
}

void SpriteAtlasEditorPanel::drawSliceEditor() {
    const auto &atlas = m_model.getAtlas();
    if (m_selected < 0 || m_selected >= static_cast<int>(atlas.regions.size())) {
        ImGui::TextDisabled("Select a slice");
        return;
    }
    const auto &region = atlas.regions[static_cast<std::size_t>(m_selected)];
    ImGui::Text("Slice: %s (page %u)", region.name.c_str(), region.page);
    int rect[4]{static_cast<int>(region.rect[0]), static_cast<int>(region.rect[1]), static_cast<int>(region.rect[2]),
                static_cast<int>(region.rect[3])};
    ImGui::SetNextItemWidth(240.0F);
    if (ImGui::InputInt4("Rect", rect) && ImGui::IsItemDeactivatedAfterEdit()) {
        const std::array<std::uint32_t, 4> next{
            static_cast<std::uint32_t>(std::max(rect[0], 0)), static_cast<std::uint32_t>(std::max(rect[1], 0)),
            static_cast<std::uint32_t>(std::max(rect[2], 0)), static_cast<std::uint32_t>(std::max(rect[3], 0))};
        if (const auto edited = m_model.setRect(region.name, next); !edited) {
            m_status = edited.error().detail;
        }
    }
    float pivot[2]{region.pivot[0], region.pivot[1]};
    ImGui::SetNextItemWidth(240.0F);
    if (ImGui::InputFloat2("Pivot", pivot) && ImGui::IsItemDeactivatedAfterEdit()) {
        if (const auto edited = m_model.setPivot(region.name, {pivot[0], pivot[1]}); !edited) {
            m_status = edited.error().detail;
        }
    }
    int border[4]{static_cast<int>(region.border[0]), static_cast<int>(region.border[1]),
                  static_cast<int>(region.border[2]), static_cast<int>(region.border[3])};
    ImGui::SetNextItemWidth(240.0F);
    if (ImGui::InputInt4("Border", border) && ImGui::IsItemDeactivatedAfterEdit()) {
        const std::array<std::uint32_t, 4> next{
            static_cast<std::uint32_t>(std::max(border[0], 0)), static_cast<std::uint32_t>(std::max(border[1], 0)),
            static_cast<std::uint32_t>(std::max(border[2], 0)), static_cast<std::uint32_t>(std::max(border[3], 0))};
        if (const auto edited = m_model.setBorder(region.name, next); !edited) {
            m_status = edited.error().detail;
        }
    }
    int shape = static_cast<int>(region.physics_shape);
    ImGui::SetNextItemWidth(240.0F);
    if (ImGui::Combo("Physics", &shape, k_shapes, IM_ARRAYSIZE(k_shapes))) {
        float size[2]{region.physics_size[0], region.physics_size[1]};
        if (shape == static_cast<int>(SpritePhysicsShape::None)) {
            size[0] = size[1] = 0.0F;
        } else if (shape == static_cast<int>(SpritePhysicsShape::Box) && (size[0] <= 0.0F || size[1] <= 0.0F)) {
            size[0] = static_cast<float>(region.rect[2]) * 0.5F;
            size[1] = static_cast<float>(region.rect[3]) * 0.5F;
        } else if (shape == static_cast<int>(SpritePhysicsShape::Circle) && size[0] <= 0.0F) {
            size[0] = static_cast<float>(std::min(region.rect[2], region.rect[3])) * 0.5F;
        }
        if (const auto edited =
                m_model.setPhysics(region.name, static_cast<SpritePhysicsShape>(shape), {size[0], size[1]});
            !edited) {
            m_status = edited.error().detail;
        }
    }
    float shape_size[2]{region.physics_size[0], region.physics_size[1]};
    ImGui::SetNextItemWidth(240.0F);
    if (region.physics_shape != SpritePhysicsShape::None && ImGui::InputFloat2("Shape size", shape_size) &&
        ImGui::IsItemDeactivatedAfterEdit()) {
        if (const auto edited = m_model.setPhysics(region.name, region.physics_shape, {shape_size[0], shape_size[1]});
            !edited) {
            m_status = edited.error().detail;
        }
    }
    if (ImGui::Button("Remove slice")) {
        if (const auto removed = m_model.removeRegion(region.name); !removed) {
            m_status = removed.error().detail;
        } else {
            m_selected = std::min(m_selected, static_cast<int>(m_model.regionCount()) - 1);
        }
    }
    ImGui::SameLine();
    if (ImGui::Button("Rename to")) {
        if (const auto renamed = m_model.renameRegion(region.name, m_new_slice); !renamed) {
            m_status = renamed.error().detail;
        }
    }
    ImGui::SameLine();
    ImGui::SetNextItemWidth(140.0F);
    ImGui::InputText("##rename", &m_new_slice);
}

void SpriteAtlasEditorPanel::draw() {
    if (!m_visible) {
        return;
    }
    if (m_focus) {
        ImGui::SetNextWindowFocus();
        m_focus = false;
    }
    if (!ImGui::Begin("Sprite Atlas", &m_visible)) {
        ImGui::End();
        return;
    }
    ImGui::TextDisabled("%s", m_path.string().c_str());
    if (ImGui::Button("Save")) {
        static_cast<void>(save());
    }
    ImGui::SameLine();
    if (ImGui::Button("Reload")) {
        const auto path = m_path;
        m_model = SpriteAtlasEditorModel{};
        open(path);
    }
    ImGui::SameLine();
    ImGui::SetNextItemWidth(140.0F);
    ImGui::InputText("##new", &m_new_slice);
    ImGui::SameLine();
    if (ImGui::Button("Add slice")) {
        const auto &pages = m_model.getAtlas().pages;
        if (!pages.empty()) {
            const auto rect = std::array<std::uint32_t, 4>{0, 0, pages.front().width, pages.front().height};
            if (const auto added = m_model.addRegion(m_new_slice, rect); !added) {
                m_status = added.error().detail;
            } else {
                m_selected = static_cast<int>(m_model.regionCount()) - 1;
            }
        }
    }
    ImGui::Separator();
    drawPages();
    ImGui::Separator();
    drawSliceList();
    ImGui::SameLine();
    ImGui::BeginGroup();
    drawSliceEditor();
    ImGui::EndGroup();
    if (!m_status.empty()) {
        ImGui::Separator();
        ImGui::TextWrapped("%s", m_status.c_str());
    }
    ImGui::End();
}

} // namespace star::editor
