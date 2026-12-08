#pragma once

#include "editor/sprite_atlas_editor.hpp"

#include <filesystem>
#include <string>

namespace star::editor {

// Atlas panel: page table, slice list and slice editing on top of SpriteAtlasEditorModel.
class SpriteAtlasEditorPanel {
  public:
    void open(const std::filesystem::path &path);
    void draw();
    [[nodiscard]] bool save();
    [[nodiscard]] bool isDirty() const noexcept { return m_model.isDirty(); }
    [[nodiscard]] const std::string &getStatus() const noexcept { return m_status; }

  private:
    void drawPages();
    void drawSliceList();
    void drawSliceEditor();

    std::filesystem::path m_path;
    SpriteAtlasEditorModel m_model;
    std::string m_status;
    std::string m_new_slice = "slice";
    int m_selected = -1;
    bool m_visible = false;
    bool m_focus = false;
};

} // namespace star::editor
