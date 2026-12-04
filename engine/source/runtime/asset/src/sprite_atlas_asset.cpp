#include "asset/sprite_atlas_asset.hpp"

#include <algorithm>
#include <array>
#include <charconv>
#include <cmath>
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

std::optional<float> real(std::string_view source) {
    if (source.empty()) {
        return std::nullopt;
    }
    float value = 0.0F;
    const auto end = source.data() + source.size();
    const auto result = std::from_chars(source.data(), end, value);
    return result.ec == std::errc{} && result.ptr == end && std::isfinite(value) ? std::optional(value) : std::nullopt;
}

ArchiveValue scalar(std::uint32_t value) { return {PlainScalar{std::to_string(value)}}; }

ArchiveValue scalar(float value) {
    std::array<char, 32> buffer{};
    const auto result = std::to_chars(buffer.data(), buffer.data() + buffer.size(), value);
    return {PlainScalar{std::string(buffer.data(), result.ptr)}};
}

std::string_view shapeName(SpritePhysicsShape shape) {
    switch (shape) {
    case SpritePhysicsShape::Box:
        return "Box";
    case SpritePhysicsShape::Circle:
        return "Circle";
    case SpritePhysicsShape::None:
        break;
    }
    return "None";
}

std::optional<SpritePhysicsShape> parseShape(std::string_view name) {
    if (name == "None" || name.empty()) {
        return SpritePhysicsShape::None;
    }
    if (name == "Box") {
        return SpritePhysicsShape::Box;
    }
    if (name == "Circle") {
        return SpritePhysicsShape::Circle;
    }
    return std::nullopt;
}

bool validAtlas(const SpriteAtlasAsset &atlas) {
    if (atlas.pages.empty() || atlas.pages.size() > SpriteAtlasAsset::max_pages ||
        atlas.regions.size() > SpriteAtlasAsset::max_regions) {
        return false;
    }
    std::set<std::string_view> page_names;
    for (const auto &page : atlas.pages) {
        if (page.name.empty() || !page_names.insert(page.name).second || !page.texture.isValid() || page.width == 0 ||
            page.height == 0) {
            return false;
        }
    }
    std::set<std::string_view> region_names;
    for (const auto &region : atlas.regions) {
        const auto &[x, y, width, height] = region.rect;
        if (region.name.empty() || !region_names.insert(region.name).second || region.page >= atlas.pages.size()) {
            return false;
        }
        const auto &page = atlas.pages[region.page];
        if (width == 0 || height == 0 || x >= page.width || y >= page.height || width > page.width - x ||
            height > page.height - y) {
            return false;
        }
        if (!std::isfinite(region.pivot[0]) || !std::isfinite(region.pivot[1]) || region.pivot[0] < 0.0F ||
            region.pivot[0] > 1.0F || region.pivot[1] < 0.0F || region.pivot[1] > 1.0F) {
            return false;
        }
        // Nine slice margins must leave a stretchable centre.
        const auto &[left, bottom, right, top] = region.border;
        if (left + right > width || bottom + top > height) {
            return false;
        }
        if (!std::isfinite(region.physics_size[0]) || !std::isfinite(region.physics_size[1]) ||
            region.physics_size[0] < 0.0F || region.physics_size[1] < 0.0F) {
            return false;
        }
        if (region.physics_shape == SpritePhysicsShape::Box &&
            (region.physics_size[0] <= 0.0F || region.physics_size[1] <= 0.0F)) {
            return false;
        }
        if (region.physics_shape == SpritePhysicsShape::Circle && region.physics_size[0] <= 0.0F) {
            return false;
        }
    }
    return true;
}

std::expected<void, ArchiveError> checkType(const ArchiveDocument &document) {
    if (document.type_name != "SpriteAtlas") {
        return std::unexpected(ArchiveError{ArchiveErrorCode::TypeMismatch, "/Type"});
    }
    if (document.version != 1) {
        return std::unexpected(ArchiveError{ArchiveErrorCode::UnsupportedVersion, "/Version"});
    }
    return {};
}

} // namespace

std::expected<SpriteAtlasAsset, ArchiveError> readSpriteAtlas(const ArchiveDocument &document) {
    if (const auto checked = checkType(document); !checked) {
        return std::unexpected(checked.error());
    }
    const auto &fields = document.fields;
    const auto *pages = field<Sequence>(fields, "Pages");
    const auto *regions = field<Sequence>(fields, "Regions");
    if (pages == nullptr || pages->empty() || pages->size() > SpriteAtlasAsset::max_pages) {
        return invalid("/Pages");
    }
    SpriteAtlasAsset result;
    for (const auto &value : *pages) {
        const auto *page = std::get_if<Mapping>(&value.value);
        if (page == nullptr) {
            return invalid("/Pages");
        }
        const auto texture = Guid::parse(text(*page, "Texture"));
        const auto width = number(text(*page, "Width"));
        const auto height = number(text(*page, "Height"));
        if (!texture || !width || !height) {
            return invalid("/Pages");
        }
        result.pages.push_back(SpriteAtlasPage{std::string(text(*page, "Name")), *texture, *width, *height});
    }
    if (regions != nullptr) {
        if (regions->size() > SpriteAtlasAsset::max_regions) {
            return invalid("/Regions");
        }
        for (const auto &value : *regions) {
            const auto *region = std::get_if<Mapping>(&value.value);
            const auto *rect = region != nullptr ? field<Sequence>(*region, "Rect") : nullptr;
            if (region == nullptr || rect == nullptr || rect->size() != 4) {
                return invalid("/Regions/Rect");
            }
            SpriteRegion entry;
            entry.name = std::string(text(*region, "Name"));
            entry.page = number(text(*region, "Page")).value_or(0U);
            for (std::size_t index = 0; index < entry.rect.size(); ++index) {
                const auto dimension = number(text((*rect)[index]));
                if (!dimension) {
                    return invalid("/Regions/Rect");
                }
                entry.rect[index] = *dimension;
            }
            if (const auto *pivot = field<Sequence>(*region, "Pivot"); pivot != nullptr) {
                if (pivot->size() != 2) {
                    return invalid("/Regions/Pivot");
                }
                for (std::size_t index = 0; index < entry.pivot.size(); ++index) {
                    const auto coordinate = real(text((*pivot)[index]));
                    if (!coordinate) {
                        return invalid("/Regions/Pivot");
                    }
                    entry.pivot[index] = *coordinate;
                }
            }
            if (const auto *border = field<Sequence>(*region, "Border"); border != nullptr) {
                if (border->size() != 4) {
                    return invalid("/Regions/Border");
                }
                for (std::size_t index = 0; index < entry.border.size(); ++index) {
                    const auto margin = number(text((*border)[index]));
                    if (!margin) {
                        return invalid("/Regions/Border");
                    }
                    entry.border[index] = *margin;
                }
            }
            const auto shape = parseShape(text(*region, "Shape"));
            if (!shape) {
                return invalid("/Regions/Shape");
            }
            entry.physics_shape = *shape;
            if (const auto *size = field<Sequence>(*region, "ShapeSize"); size != nullptr) {
                if (size->size() != 2) {
                    return invalid("/Regions/ShapeSize");
                }
                for (std::size_t index = 0; index < entry.physics_size.size(); ++index) {
                    const auto extent = real(text((*size)[index]));
                    if (!extent) {
                        return invalid("/Regions/ShapeSize");
                    }
                    entry.physics_size[index] = *extent;
                }
            }
            result.regions.push_back(std::move(entry));
        }
    }
    if (!validAtlas(result)) {
        return invalid("/Regions");
    }
    return result;
}

std::expected<ArchiveDocument, ArchiveError> writeSpriteAtlas(const SpriteAtlasAsset &atlas) {
    if (!validAtlas(atlas)) {
        return invalid("/Regions");
    }
    Sequence pages;
    for (const auto &page : atlas.pages) {
        pages.push_back({Mapping{{"Name", {page.name}},
                                 {"Texture", {page.texture.toString()}},
                                 {"Width", scalar(page.width)},
                                 {"Height", scalar(page.height)}}});
    }
    Sequence regions;
    for (const auto &region : atlas.regions) {
        Sequence rect;
        for (const auto coordinate : region.rect) {
            rect.push_back(scalar(coordinate));
        }
        Sequence pivot;
        for (const auto coordinate : region.pivot) {
            pivot.push_back(scalar(coordinate));
        }
        Sequence border;
        for (const auto margin : region.border) {
            border.push_back(scalar(margin));
        }
        Sequence shape_size;
        for (const auto extent : region.physics_size) {
            shape_size.push_back(scalar(extent));
        }
        regions.push_back({Mapping{{"Name", {region.name}},
                                   {"Page", scalar(region.page)},
                                   {"Rect", {std::move(rect)}},
                                   {"Pivot", {std::move(pivot)}},
                                   {"Border", {std::move(border)}},
                                   {"Shape", {std::string(shapeName(region.physics_shape))}},
                                   {"ShapeSize", {std::move(shape_size)}}}});
    }
    return ArchiveDocument{"SpriteAtlas", 1, {{"Pages", {std::move(pages)}}, {"Regions", {std::move(regions)}}}};
}

const SpriteRegion *findSpriteRegion(const SpriteAtlasAsset &atlas, std::string_view name) noexcept {
    const auto found =
        std::ranges::find_if(atlas.regions, [name](const SpriteRegion &region) { return region.name == name; });
    return found == atlas.regions.end() ? nullptr : &*found;
}

const SpriteAtlasPage *findSpriteAtlasPage(const SpriteAtlasAsset &atlas, std::string_view name) noexcept {
    const auto found =
        std::ranges::find_if(atlas.pages, [name](const SpriteAtlasPage &page) { return page.name == name; });
    return found == atlas.pages.end() ? nullptr : &*found;
}

} // namespace star
