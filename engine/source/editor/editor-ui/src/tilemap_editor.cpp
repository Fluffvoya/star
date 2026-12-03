#include "tilemap_editor.hpp"

#include "editor/file_io.hpp"
#include "platform/mapped_file.hpp"

#include <imgui.h>
#include <misc/cpp/imgui_stdlib.h>

#include <algorithm>
#include <exception>
#include <format>

namespace star::editor {
namespace {

std::expected<serialization::ArchiveDocument, std::string> readDocument(const std::filesystem::path &path) {
    const auto file = MappedFile::open(path);
    if (!file || file->getBytes().empty()) {
        return std::unexpected("Cannot read " + path.string());
    }
    const auto bytes = file->getBytes();
    auto document = serialization::readYaml({reinterpret_cast<const char *>(bytes.data()), bytes.size()});
    if (!document) {
        return std::unexpected("Invalid YAML in " + path.string() + " at " + document.error().path);
    }
    return std::move(*document);
}

std::expected<TilesetAsset, std::string> loadTileset(const std::filesystem::path &path) {
    const auto document = readDocument(path);
    if (!document) {
        return std::unexpected(document.error());
    }
    auto tileset = readTileset(*document);
    if (!tileset) {
        return std::unexpected("Invalid tileset at " + tileset.error().path);
    }
    return std::move(*tileset);
}

ImU32 swatch(std::uint32_t tint) {
    return IM_COL32((tint >> 24U) & 255U, (tint >> 16U) & 255U, (tint >> 8U) & 255U, tint & 255U);
}

} // namespace

void TilemapEditor::open(const std::filesystem::path &path) {
    m_visible = m_focus = true;
    if (m_path == path && m_map) {
        return;
    }
    if (m_dirty) {
        m_status = "Save the current tile map before opening another";
        return;
    }
    try {
        const auto document = readDocument(path);
        if (!document) {
            m_status = document.error();
            return;
        }
        auto map = readTilemap(*document);
        if (!map) {
            m_status = "Invalid tile map at " + map.error().path;
            return;
        }
        auto tileset = loadTileset(path.parent_path() / map->tileset);
        if (!tileset || !tilesFitPalette(*map, *tileset)) {
            m_status = tileset ? "A cell references a tile missing from the palette" : tileset.error();
            return;
        }
        m_path = path;
        m_map = std::move(*map);
        m_tileset = std::move(*tileset);
        m_layer = 0;
        m_tile = 0;
        m_anchor.reset();
        m_status.clear();
    } catch (const std::exception &error) {
        m_status = error.what();
    }
}

void TilemapEditor::create(const std::filesystem::path &path) {
    m_visible = m_focus = true;
    if (m_dirty) {
        m_status = "Save the current tile map before creating another";
        return;
    }
    try {
        auto tileset = loadTileset(path);
        if (!tileset) {
            m_status = tileset.error();
            return;
        }
        auto target = path;
        target.replace_extension(".tilemap");
        std::error_code error;
        for (std::size_t suffix = 2; std::filesystem::exists(target, error); ++suffix) {
            target = path.parent_path() / std::format("{} {}.tilemap", path.stem().string(), suffix);
        }
        if (error) {
            m_status = "Cannot choose a tile map path";
            return;
        }
        constexpr std::uint32_t width = 32;
        constexpr std::uint32_t height = 18;
        m_map = TilemapAsset{path.filename().string(), width, height,
                            {{"Terrain", std::vector<std::uint32_t>(width * height)}}};
        m_path = std::move(target);
        m_tileset = std::move(*tileset);
        m_layer = 0;
        m_tile = 1;
        m_anchor.reset();
        m_status.clear();
        m_dirty = true;
    } catch (const std::exception &error) {
        m_status = error.what();
    }
}

bool TilemapEditor::save() {
    if (!m_map || !m_dirty) {
        return true;
    }
    try {
        const auto document = writeTilemap(*m_map);
        if (!document) {
            m_status = "Cannot serialize tile map at " + document.error().path;
            return false;
        }
        const auto yaml = serialization::writeYaml(*document);
        if (!yaml) {
            m_status = "Cannot write tile map YAML at " + yaml.error().path;
            return false;
        }
        if (const auto written = writeEditorFile(m_path, *yaml); !written) {
            m_status = written.error().message;
            return false;
        }
        m_dirty = false;
        m_status = "Saved";
        return true;
    } catch (const std::exception &error) {
        m_status = error.what();
        return false;
    }
}

std::uint32_t &TilemapEditor::at(Cell cell) {
    return m_map->layers[m_layer].cells[static_cast<std::size_t>(cell.y) * m_map->width + cell.x];
}

void TilemapEditor::paint(Cell cell) {
    auto &tile = at(cell);
    if (tile != m_tile) {
        tile = m_tile;
        m_dirty = true;
    }
}

void TilemapEditor::fill(Cell origin) {
    const auto target = at(origin);
    if (target == m_tile) {
        return;
    }
    std::vector<Cell> queue;
    queue.reserve(m_map->layers[m_layer].cells.size());
    const auto include = [&](Cell cell) {
        if (at(cell) == target) {
            paint(cell);
            queue.push_back(cell);
        }
    };
    include(origin);
    for (std::size_t index = 0; index < queue.size(); ++index) {
        const auto [x, y] = queue[index];
        if (x > 0) {
            include({x - 1, y});
        }
        if (y > 0) {
            include({x, y - 1});
        }
        if (x + 1 < m_map->width) {
            include({x + 1, y});
        }
        if (y + 1 < m_map->height) {
            include({x, y + 1});
        }
    }
}

void TilemapEditor::drawPalette() {
    ImGui::TextUnformatted("Tiles");
    if (ImGui::Selectable("Erase", m_tile == 0)) {
        m_tile = 0;
    }
    for (std::size_t index = 0; index < m_tileset.tiles.size(); ++index) {
        const auto &tile = m_tileset.tiles[index];
        const auto id = static_cast<std::uint32_t>(index + 1);
        ImGui::PushID(static_cast<int>(id));
        const auto origin = ImGui::GetCursorScreenPos();
        if (ImGui::Selectable(tile.name.c_str(), m_tile == id)) {
            m_tile = id;
        }
        const auto right = origin.x + ImGui::GetContentRegionAvail().x;
        ImGui::GetWindowDrawList()->AddRectFilled({right - 15, origin.y}, {right - 3, origin.y + 12}, swatch(tile.tint));
        ImGui::PopID();
    }
}

void TilemapEditor::drawCanvas() {
    const auto origin = ImGui::GetCursorScreenPos();
    const ImVec2 size{static_cast<float>(m_map->width) * m_cell_size,
                      static_cast<float>(m_map->height) * m_cell_size};
    const auto *window_draw_list = ImGui::GetWindowDrawList();
    const auto minimum = window_draw_list->GetClipRectMin();
    const auto maximum = window_draw_list->GetClipRectMax();
    ImGui::InvisibleButton("Tiles", size);
    const auto cursor = ImGui::GetIO().MousePos;
    const auto coordinate = [this](float value, std::uint32_t extent) {
        return static_cast<std::uint32_t>(std::clamp(value / m_cell_size, 0.0F, static_cast<float>(extent)));
    };
    const Cell cell{coordinate(cursor.x - origin.x, m_map->width), coordinate(cursor.y - origin.y, m_map->height)};
    const bool hover = ImGui::IsItemHovered() && cell.x < m_map->width && cell.y < m_map->height;
    if (hover && ImGui::IsItemClicked()) {
        switch (m_tool) {
        case Tool::Brush:
            paint(cell);
            break;
        case Tool::Fill:
            fill(cell);
            break;
        case Tool::Rectangle:
            if (m_anchor) {
                const auto [anchor_x, anchor_y] = *m_anchor;
                for (auto y = std::min(anchor_y, cell.y); y <= std::max(anchor_y, cell.y); ++y) {
                    for (auto x = std::min(anchor_x, cell.x); x <= std::max(anchor_x, cell.x); ++x) {
                        paint({x, y});
                    }
                }
                m_anchor.reset();
            } else {
                m_anchor = cell;
            }
            break;
        case Tool::Pick:
            m_tile = at(cell);
            m_tool = Tool::Brush;
            break;
        }
    }
    if (hover && m_tool == Tool::Brush && ImGui::IsItemActive() && ImGui::IsMouseDown(ImGuiMouseButton_Left)) {
        paint(cell);
    }
    const bool preview = m_anchor && hover;
    const Cell first = preview ? Cell{std::min(m_anchor->x, cell.x), std::min(m_anchor->y, cell.y)} : Cell{};
    const Cell last = preview ? Cell{std::max(m_anchor->x, cell.x), std::max(m_anchor->y, cell.y)} : Cell{};
    if (ImGui::IsWindowFocused(ImGuiFocusedFlags_RootAndChildWindows) && ImGui::IsKeyPressed(ImGuiKey_Escape)) {
        m_anchor.reset();
    }
    auto *draw = ImGui::GetWindowDrawList();
    const auto upper = [](std::uint32_t end, std::uint32_t extent) { return end < extent ? end + 1 : extent; };
    const auto end_y = upper(coordinate(maximum.y - origin.y, m_map->height), m_map->height);
    const auto end_x = upper(coordinate(maximum.x - origin.x, m_map->width), m_map->width);
    const auto begin_x = coordinate(minimum.x - origin.x, m_map->width);
    for (auto y = coordinate(minimum.y - origin.y, m_map->height); y < end_y; ++y) {
        for (auto x = begin_x; x < end_x; ++x) {
            const auto index = static_cast<std::size_t>(y) * m_map->width + x;
            std::uint32_t id = 0;
            bool solid = false;
            for (const auto &layer : m_map->layers) {
                const auto tile = layer.cells[index];
                if (tile != 0) {
                    id = tile;
                    solid |= m_tileset.tiles[tile - 1].solid;
                }
            }
            const ImVec2 a{origin.x + static_cast<float>(x) * m_cell_size,
                           origin.y + static_cast<float>(y) * m_cell_size};
            const ImVec2 b{a.x + m_cell_size, a.y + m_cell_size};
            draw->AddRectFilled(a, b, id == 0 ? IM_COL32(34, 39, 49, 255) : swatch(m_tileset.tiles[id - 1].tint));
            draw->AddRect(a, b, IM_COL32(14, 18, 24, 180));
            if (solid && m_collisions) {
                draw->AddLine(a, b, IM_COL32(255, 184, 72, 255), 2.0F);
            }
            if ((hover && x == cell.x && y == cell.y) ||
                (preview && x >= first.x && x <= last.x && y >= first.y && y <= last.y)) {
                draw->AddRect(a, b, IM_COL32_WHITE, 0.0F, 0, 2.0F);
            }
        }
    }
}

void TilemapEditor::draw() {
    if (!m_visible) {
        return;
    }
    if (m_focus) {
        ImGui::SetNextWindowFocus();
        m_focus = false;
    }
    ImGui::SetNextWindowSize({780, 500}, ImGuiCond_FirstUseEver);
    const auto flags = m_dirty ? ImGuiWindowFlags_UnsavedDocument : ImGuiWindowFlags_None;
    if (ImGui::Begin("Tile Map", &m_visible, flags)) {
        if (m_map) {
            ImGui::TextUnformatted(m_path.filename().string().c_str());
            ImGui::SameLine();
            ImGui::BeginDisabled(!m_dirty);
            if (ImGui::Button("Save Tile Map")) {
                static_cast<void>(save());
            }
            ImGui::EndDisabled();
            constexpr std::array tools{"Brush", "Fill", "Rectangle", "Pick"};
            ImGui::SetNextItemWidth(115);
            if (ImGui::BeginCombo("Tool", tools[static_cast<std::size_t>(m_tool)])) {
                for (std::size_t index = 0; index < tools.size(); ++index) {
                    if (ImGui::Selectable(tools[index], index == static_cast<std::size_t>(m_tool))) {
                        m_tool = static_cast<Tool>(index);
                        m_anchor.reset();
                    }
                }
                ImGui::EndCombo();
            }
            ImGui::SameLine();
            ImGui::SetNextItemWidth(145);
            if (ImGui::BeginCombo("Layer", m_map->layers[m_layer].name.c_str())) {
                for (std::size_t index = 0; index < m_map->layers.size(); ++index) {
                    if (ImGui::Selectable(m_map->layers[index].name.c_str(), index == m_layer)) {
                        m_layer = index;
                        m_anchor.reset();
                    }
                }
                ImGui::EndCombo();
            }
            ImGui::SameLine();
            ImGui::BeginDisabled(m_map->layers.size() >= TilemapAsset::max_layers);
            if (ImGui::Button("Add Layer")) {
                std::size_t suffix = m_map->layers.size() + 1;
                std::string name;
                do {
                    name = std::format("Layer {}", suffix++);
                } while (std::ranges::find(m_map->layers, name, &TilemapLayerAsset::name) != m_map->layers.end());
                const auto cells = static_cast<std::size_t>(m_map->width) * m_map->height;
                m_map->layers.push_back({std::move(name), std::vector<std::uint32_t>(cells)});
                m_layer = m_map->layers.size() - 1;
                m_dirty = true;
            }
            ImGui::EndDisabled();
            ImGui::SameLine();
            ImGui::Checkbox("Collisions", &m_collisions);
            ImGui::SetNextItemWidth(125);
            ImGui::SliderFloat("Zoom", &m_cell_size, 8.0F, 48.0F, "%.0f px");
            if (m_tool == Tool::Rectangle) {
                ImGui::SameLine();
                ImGui::TextDisabled("Click opposite corners");
            }
        }
        if (!m_status.empty()) {
            ImGui::TextWrapped("%s", m_status.c_str());
        }
        if (m_map) {
            if (ImGui::BeginChild("Palette", {170, 0}, ImGuiChildFlags_Borders)) {
                drawPalette();
            }
            ImGui::EndChild();
            ImGui::SameLine();
            if (ImGui::BeginChild("Canvas", {0, 0}, ImGuiChildFlags_Borders, ImGuiWindowFlags_HorizontalScrollbar)) {
                drawCanvas();
            }
            ImGui::EndChild();
        }
    }
    ImGui::End();
}

} // namespace star::editor
