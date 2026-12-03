#pragma once

#include "asset/tilemap_asset.hpp"

#include <filesystem>
#include <optional>

namespace star::editor {

class TilemapEditor {
  public:
    void open(const std::filesystem::path &path);
    void create(const std::filesystem::path &tileset);
    void draw();
    [[nodiscard]] bool save();
    [[nodiscard]] bool isDirty() const noexcept { return m_dirty; }
    [[nodiscard]] const std::string &getStatus() const noexcept { return m_status; }

  private:
    enum class Tool { Brush, Fill, Rectangle, Pick };
    struct Cell {
        std::uint32_t x;
        std::uint32_t y;
    };

    [[nodiscard]] std::uint32_t &at(Cell cell);
    void paint(Cell cell);
    void fill(Cell cell);
    void drawPalette();
    void drawCanvas();

    std::filesystem::path m_path;
    std::optional<TilemapAsset> m_map;
    TilesetAsset m_tileset;
    std::string m_status;
    std::size_t m_layer = 0;
    std::uint32_t m_tile = 0;
    Tool m_tool = Tool::Brush;
    std::optional<Cell> m_anchor;
    float m_cell_size = 22.0F;
    bool m_collisions = false;
    bool m_visible = false;
    bool m_focus = false;
    bool m_dirty = false;
};

} // namespace star::editor
