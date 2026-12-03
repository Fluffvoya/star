#include "asset/tilemap_asset.hpp"

#include <algorithm>
#include <charconv>
#include <optional>
#include <set>
#include <utility>

namespace star {
namespace {

using namespace serialization;
using Mapping = ArchiveValue::Mapping;
using Sequence = ArchiveValue::Sequence;

auto invalid(std::string field) {
    return std::unexpected(ArchiveError{ArchiveErrorCode::InvalidInput, std::move(field)});
}

std::string_view text(const ArchiveValue &value) {
    if (const auto *scalar = std::get_if<PlainScalar>(&value.value)) {
        return scalar->text;
    }
    if (const auto *quoted = std::get_if<std::string>(&value.value)) {
        return *quoted;
    }
    return {};
}

template <class T> const T *field(const Mapping &fields, std::string_view key) {
    const auto found = fields.find(key);
    return found == fields.end() ? nullptr : std::get_if<T>(&found->second.value);
}

std::string_view text(const Mapping &fields, std::string_view key) {
    const auto found = fields.find(key);
    return found == fields.end() ? std::string_view{} : text(found->second);
}

std::optional<std::uint32_t> number(std::string_view source) {
    if (source.empty()) {
        return std::nullopt;
    }
    std::uint32_t value = 0;
    const auto end = source.data() + source.size();
    const auto result = std::from_chars(source.data(), end, value);
    return result.ec == std::errc{} && result.ptr == end ? std::optional(value) : std::nullopt;
}

ArchiveValue scalar(std::uint32_t value) { return {PlainScalar{std::to_string(value)}}; }

bool validTileset(const TilesetAsset &tileset) {
    if (!tileset.atlas.isValid() || tileset.width == 0 || tileset.height == 0 || tileset.tiles.empty() ||
        tileset.tiles.size() > 4096) {
        return false;
    }
    std::set<std::string_view> names;
    return std::ranges::all_of(tileset.tiles, [&](const TileAssetEntry &tile) {
        const auto [x, y, width, height] = tile.rect;
        return !tile.name.empty() && names.insert(tile.name).second && width > 0 && height > 0 && x < tileset.width &&
               y < tileset.height && width <= tileset.width - x && height <= tileset.height - y;
    });
}

bool validTilemap(const TilemapAsset &tilemap) {
    if (!tilemap.tileset.ends_with(".tileset") || tilemap.tileset.size() <= std::string_view(".tileset").size() ||
        tilemap.tileset.find_first_of("/\\:") != std::string::npos || tilemap.tileset.contains('\0') ||
        tilemap.width == 0 || tilemap.height == 0 || tilemap.width > TilemapAsset::max_extent ||
        tilemap.height > TilemapAsset::max_extent || tilemap.layers.empty() ||
        tilemap.layers.size() > TilemapAsset::max_layers) {
        return false;
    }
    std::set<std::string_view> names;
    return std::ranges::all_of(tilemap.layers, [&](const TilemapLayerAsset &layer) {
        return !layer.name.empty() && names.insert(layer.name).second &&
               layer.cells.size() == static_cast<std::size_t>(tilemap.width) * tilemap.height;
    });
}

std::expected<void, ArchiveError> checkType(const ArchiveDocument &document, std::string_view type) {
    if (document.type_name != type) {
        return std::unexpected(ArchiveError{ArchiveErrorCode::TypeMismatch, "/Type"});
    }
    if (document.version != 1) {
        return std::unexpected(ArchiveError{ArchiveErrorCode::UnsupportedVersion, "/Version"});
    }
    return {};
}

} // namespace

std::expected<TilesetAsset, ArchiveError> readTileset(const ArchiveDocument &document) {
    if (const auto checked = checkType(document, "Tileset"); !checked) {
        return std::unexpected(checked.error());
    }
    const auto &fields = document.fields;
    const auto atlas = Guid::parse(text(fields, "Atlas"));
    const auto width = number(text(fields, "Width"));
    const auto height = number(text(fields, "Height"));
    const auto *tiles = field<Sequence>(fields, "Tiles");
    if (!atlas || !width || !height || tiles == nullptr || tiles->size() > 4096) {
        return invalid("/Tiles");
    }
    TilesetAsset result{*atlas, *width, *height, {}};
    for (const auto &value : *tiles) {
        const auto *tile = std::get_if<Mapping>(&value.value);
        if (tile == nullptr) {
            return invalid("/Tiles");
        }
        const auto *rect = field<Sequence>(*tile, "Rect");
        const auto tint = tile->contains("Tint") ? number(text(*tile, "Tint")) : std::optional(0xffffffffU);
        const auto solid = text(*tile, "Solid");
        if (rect == nullptr || rect->size() != 4 || !tint ||
            (tile->contains("Solid") && solid != "true" && solid != "false")) {
            return invalid("/Tiles");
        }
        auto &entry = result.tiles.emplace_back(TileAssetEntry{std::string(text(*tile, "Name")), {}, *tint,
                                                                solid == "true"});
        for (std::size_t index = 0; index < entry.rect.size(); ++index) {
            const auto dimension = number(text((*rect)[index]));
            if (!dimension) {
                return invalid("/Tiles/Rect");
            }
            entry.rect[index] = *dimension;
        }
    }
    if (!validTileset(result)) {
        return invalid("/Tiles");
    }
    return result;
}

std::expected<ArchiveDocument, ArchiveError> writeTileset(const TilesetAsset &tileset) {
    if (!validTileset(tileset)) {
        return invalid("/Tiles");
    }
    Sequence tiles;
    for (const auto &tile : tileset.tiles) {
        Sequence rect;
        for (const auto coordinate : tile.rect) {
            rect.push_back(scalar(coordinate));
        }
        tiles.push_back({Mapping{{"Name", {tile.name}},
                                 {"Rect", {std::move(rect)}},
                                 {"Solid", {PlainScalar{tile.solid ? "true" : "false"}}},
                                 {"Tint", scalar(tile.tint)}}});
    }
    return ArchiveDocument{"Tileset", 1, {{"Atlas", {tileset.atlas.toString()}},
                                         {"Width", scalar(tileset.width)},
                                         {"Height", scalar(tileset.height)},
                                         {"Tiles", {std::move(tiles)}}}};
}

std::expected<TilemapAsset, ArchiveError> readTilemap(const ArchiveDocument &document) {
    if (const auto checked = checkType(document, "Tilemap"); !checked) {
        return std::unexpected(checked.error());
    }
    const auto &fields = document.fields;
    const auto width = number(text(fields, "Width"));
    const auto height = number(text(fields, "Height"));
    const auto *layers = field<Sequence>(fields, "Layers");
    if (!width || !height || *width > TilemapAsset::max_extent || *height > TilemapAsset::max_extent ||
        layers == nullptr || layers->size() > TilemapAsset::max_layers) {
        return invalid("/Layers");
    }
    TilemapAsset result{std::string(text(fields, "Tileset")), *width, *height, {}};
    for (const auto &value : *layers) {
        const auto *layer = std::get_if<Mapping>(&value.value);
        const auto *rows = layer != nullptr ? field<Sequence>(*layer, "Rows") : nullptr;
        if (rows == nullptr || rows->size() != *height) {
            return invalid("/Layers/Rows");
        }
        auto &entry = result.layers.emplace_back(TilemapLayerAsset{std::string(text(*layer, "Name")), {}});
        entry.cells.reserve(static_cast<std::size_t>(*width) * *height);
        for (const auto &row : *rows) {
            const auto *cells = std::get_if<Sequence>(&row.value);
            if (cells == nullptr || cells->size() != *width) {
                return invalid("/Layers/Rows");
            }
            for (const auto &cell : *cells) {
                const auto id = number(text(cell));
                if (!id) {
                    return invalid("/Layers/Rows");
                }
                entry.cells.push_back(*id);
            }
        }
    }
    if (!validTilemap(result)) {
        return invalid("/Layers");
    }
    return result;
}

std::expected<ArchiveDocument, ArchiveError> writeTilemap(const TilemapAsset &tilemap) {
    if (!validTilemap(tilemap)) {
        return invalid("/Layers");
    }
    Sequence layers;
    for (const auto &layer : tilemap.layers) {
        Sequence rows;
        std::size_t index = 0;
        for (std::uint32_t y = 0; y < tilemap.height; ++y) {
            Sequence row;
            for (std::uint32_t x = 0; x < tilemap.width; ++x) {
                row.push_back(scalar(layer.cells[index++]));
            }
            rows.push_back({std::move(row)});
        }
        layers.push_back({Mapping{{"Name", {layer.name}}, {"Rows", {std::move(rows)}}}});
    }
    return ArchiveDocument{"Tilemap", 1, {{"Tileset", {tilemap.tileset}},
                                         {"Width", scalar(tilemap.width)},
                                         {"Height", scalar(tilemap.height)},
                                         {"Layers", {std::move(layers)}}}};
}

bool tilesFitPalette(const TilemapAsset &tilemap, const TilesetAsset &tileset) {
    return std::ranges::all_of(tilemap.layers, [&](const TilemapLayerAsset &layer) {
        return std::ranges::all_of(layer.cells, [&](std::uint32_t tile) { return tile <= tileset.tiles.size(); });
    });
}

} // namespace star
