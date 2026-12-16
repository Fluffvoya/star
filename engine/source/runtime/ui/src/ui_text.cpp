#include "ui/ui_text.hpp"

#include <ft2build.h>
#include FT_FREETYPE_H
#include FT_OUTLINE_H
#include <hb-ft.h>
#include <hb.h>
#include <msdfgen.h>

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <limits>
#include <new>
#include <tuple>
#include <utility>

namespace star::ui {
namespace {

std::optional<std::string_view> stringValue(const serialization::ArchiveValue &value) {
    if (const auto *plain = std::get_if<serialization::PlainScalar>(&value.value)) {
        return plain->text;
    }
    if (const auto *quoted = std::get_if<std::string>(&value.value)) {
        return *quoted;
    }
    return {};
}

struct Scalar {
    std::uint32_t codepoint;
    std::size_t next;
};

std::optional<Scalar> decode(std::string_view utf8, std::size_t offset) {
    const auto head = static_cast<unsigned char>(utf8[offset]);
    if (head < 0x80U) {
        return Scalar{head, offset + 1};
    }
    const unsigned length = head < 0xe0U ? 2U : head < 0xf0U ? 3U : 4U;
    if (head < 0xc2U || head > 0xf4U || length > utf8.size() - offset) {
        return {};
    }
    std::uint32_t codepoint = head & (0x7fU >> length);
    for (unsigned index = 1; index < length; ++index) {
        const auto byte = static_cast<unsigned char>(utf8[offset + index]);
        if ((byte & 0xc0U) != 0x80U) {
            return {};
        }
        codepoint = (codepoint << 6U) | (byte & 0x3fU);
    }
    constexpr std::array minimum{0U, 0U, 0x80U, 0x800U, 0x10000U};
    if (codepoint < minimum[length] || codepoint > 0x10ffffU || (codepoint >= 0xd800U && codepoint <= 0xdfffU)) {
        return {};
    }
    return Scalar{codepoint, offset + length};
}

struct Face {
    ~Face() {
        if (font) {
            hb_font_destroy(font);
        }
        if (face) {
            FT_Done_Face(face);
        }
    }
    std::vector<std::byte> bytes;
    FT_Face face = nullptr;
    hb_font_t *font = nullptr;
};

struct CachedGlyph {
    Rect plane;
    Rect atlas;
};

msdfgen::Point2 point(const FT_Vector &vector) {
    return {static_cast<double>(vector.x) / 64.0, static_cast<double>(vector.y) / 64.0};
}

struct GlyphOutline {
    msdfgen::Shape &shape;
    msdfgen::Point2 pen;
    bool allocation_failed = false;

    template <typename Function> static int route(void *context, Function function) noexcept {
        auto &outline = *static_cast<GlyphOutline *>(context);
        try {
            function(outline);
            return 0;
        } catch (const std::bad_alloc &) {
            outline.allocation_failed = true;
            return 1;
        }
    }

    template <typename... Points> void edge(msdfgen::Point2 end, Points... controls) {
        shape.contours.back().addEdge(msdfgen::EdgeHolder(pen, controls..., end));
        pen = end;
    }
};

std::expected<void, TextError> readOutline(FT_Outline &source, msdfgen::Shape &shape) {
    GlyphOutline outline{shape, {}};
    const FT_Outline_Funcs callbacks{
        [](const FT_Vector *to, void *context) {
            return GlyphOutline::route(context, [&](auto &out) {
                out.shape.addContour();
                out.pen = point(*to);
            });
        },
        [](const FT_Vector *to, void *context) {
            return GlyphOutline::route(context, [&](auto &out) {
                const auto end = point(*to);
                if (out.pen != end) {
                    out.edge(end);
                }
            });
        },
        [](const FT_Vector *control, const FT_Vector *to, void *context) {
            return GlyphOutline::route(context, [&](auto &out) { out.edge(point(*to), point(*control)); });
        },
        [](const FT_Vector *a, const FT_Vector *b, const FT_Vector *to, void *context) {
            return GlyphOutline::route(context, [&](auto &out) { out.edge(point(*to), point(*a), point(*b)); });
        },
        0,
        0,
    };
    if (FT_Outline_Decompose(&source, &callbacks, &outline) != 0) {
        return std::unexpected(outline.allocation_failed ? TextError::AllocationFailed : TextError::InvalidFont);
    }
    std::erase_if(shape.contours, [](const auto &contour) { return contour.edges.empty(); });
    if (!shape.validate()) {
        return std::unexpected(TextError::InvalidFont);
    }
    return {};
}

} // namespace

std::expected<StringTable, UiError> readStringTable(const serialization::ArchiveDocument &document) {
    const auto language = document.fields.find("Language");
    const auto strings = document.fields.find("Strings");
    if (document.type_name != "StringTable" || document.version != 1 || language == document.fields.end() ||
        strings == document.fields.end() || document.fields.size() != 2) {
        return std::unexpected(UiError::InvalidDocument);
    }
    const auto locale = stringValue(language->second);
    const auto *entries = std::get_if<serialization::ArchiveValue::Mapping>(&strings->second.value);
    if (!locale || locale->empty() || !entries) {
        return std::unexpected(UiError::InvalidDocument);
    }
    StringTable table{std::string(*locale), {}};
    for (const auto &[key, member] : *entries) {
        const auto translated = stringValue(member);
        if (key.empty() || !translated) {
            return std::unexpected(UiError::InvalidDocument);
        }
        table.strings.emplace(key, *translated);
    }
    return table;
}

std::string_view localize(std::string_view text, const StringTable &table, const StringTable *fallback) noexcept {
    if (!text.starts_with('@')) {
        return text;
    }
    const auto key = text.substr(1);
    const auto found = table.strings.find(key);
    if (found != table.strings.end()) {
        return found->second;
    }
    if (fallback) {
        const auto entry = fallback->strings.find(key);
        if (entry != fallback->strings.end()) {
            return entry->second;
        }
    }
    return text;
}

struct FontAtlas::State {
    State(std::uint32_t columns, std::uint32_t rows)
        : width(columns), height(rows), bitmap(static_cast<std::size_t>(width) * height * 4) {
        // Reserve a white texel for solid UI quads.
        std::fill_n(bitmap.begin(), 4, std::byte{255});
    }
    ~State() {
        faces.clear();
        if (library) {
            FT_Done_FreeType(library);
        }
    }

    [[nodiscard]] std::uint32_t faceFor(std::uint32_t codepoint) const {
        for (std::uint32_t index = 0; index < faces.size(); ++index) {
            if (FT_Get_Char_Index(faces[index]->face, codepoint) != 0) {
                return index;
            }
        }
        return 0;
    }

    std::expected<CachedGlyph, TextError> cache(std::uint32_t font, std::uint32_t glyph, std::uint32_t size) {
        const auto key = std::tuple{font, glyph, size};
        if (const auto found = glyphs.find(key); found != glyphs.end()) {
            return found->second;
        }
        const auto face = faces[font]->face;
        if (FT_Load_Glyph(face, glyph, FT_LOAD_NO_BITMAP | FT_LOAD_NO_HINTING) != 0) {
            return std::unexpected(TextError::InvalidFont);
        }
        if (face->glyph->format != FT_GLYPH_FORMAT_OUTLINE || face->glyph->outline.n_points == 0) {
            return glyphs.emplace(key, CachedGlyph{}).first->second;
        }

        msdfgen::Shape shape;
        if (const auto outline = readOutline(face->glyph->outline, shape); !outline) {
            return std::unexpected(outline.error());
        }
        if (shape.contours.empty()) {
            return glyphs.emplace(key, CachedGlyph{}).first->second;
        }
        shape.normalize();
        shape.orientContours();
        msdfgen::edgeColoringSimple(shape, 3.0);

        constexpr double border = 3.0;
        const auto bounds = shape.getBounds();
        const double left = std::floor(bounds.l) - border;
        const double bottom = std::floor(bounds.b) - border;
        const double right = std::ceil(bounds.r) + border;
        const double top = std::ceil(bounds.t) + border;
        if (!(right > left) || !(top > bottom) || right - left > width - 2 || top - bottom > height - 2) {
            return std::unexpected(TextError::AtlasFull);
        }
        const auto glyph_width = static_cast<std::uint32_t>(right - left);
        const auto glyph_height = static_cast<std::uint32_t>(top - bottom);
        const bool new_row = next_x + glyph_width + 1 > width;
        const auto x = new_row ? 1U : next_x;
        const auto y = new_row ? next_y + row_height + 1 : next_y;
        if (y + glyph_height + 1 > height) {
            return std::unexpected(TextError::AtlasFull);
        }
        msdfgen::Bitmap<float, 3> distances(static_cast<int>(glyph_width), static_cast<int>(glyph_height));
        msdfgen::generateMSDF(distances, shape, msdfgen::Projection({1.0, 1.0}, {-left, -bottom}), msdfgen::Range(4.0));
        const CachedGlyph entry{{static_cast<float>(left), static_cast<float>(-top), static_cast<float>(glyph_width),
                                 static_cast<float>(glyph_height)},
                                {static_cast<float>(x), static_cast<float>(y), static_cast<float>(glyph_width),
                                 static_cast<float>(glyph_height)}};
        glyphs.emplace(key, entry);
        for (std::uint32_t row = 0; row < glyph_height; ++row) {
            for (std::uint32_t column = 0; column < glyph_width; ++column) {
                const auto index = (static_cast<std::size_t>(y + row) * width + x + column) * 4;
                const float *distance = distances(static_cast<int>(column), static_cast<int>(glyph_height - 1 - row));
                for (std::size_t channel = 0; channel < 3; ++channel) {
                    bitmap[index + channel] = static_cast<std::byte>(msdfgen::pixelFloatToByte(distance[channel]));
                }
                bitmap[index + 3] = std::byte{255};
            }
        }
        next_x = x + glyph_width + 1;
        next_y = y;
        row_height = new_row ? glyph_height : std::max(row_height, glyph_height);
        ++revision;
        return entry;
    }

    std::uint32_t width;
    std::uint32_t height;
    std::vector<std::byte> bitmap;
    std::vector<std::unique_ptr<Face>> faces;
    std::map<std::tuple<std::uint32_t, std::uint32_t, std::uint32_t>, CachedGlyph> glyphs;
    FT_Library library = nullptr;
    std::uint32_t next_x = 1, next_y = 1, row_height = 0;
    std::uint64_t revision = 1;
};

std::expected<std::vector<std::byte>, TextError> FontAtlas::cookFont(std::span<const std::byte> bytes) try {
    auto atlas = create();
    if (!atlas || !atlas->addFont(bytes)) {
        return std::unexpected(TextError::InvalidFont);
    }
    for (char ch = 32; ch < 127; ++ch) {
        if (auto shaped = atlas->shape(std::string_view(&ch, 1), 24); !shaped) {
            return std::unexpected(shaped.error());
        }
    }
    const auto &state = *atlas->m_state;
    std::vector<std::byte> data;
    const auto word = [&](std::uint32_t value) {
        for (unsigned i = 0; i < 4; ++i) {
            data.push_back(static_cast<std::byte>((value >> (8 * i)) & 255U));
        }
    };
    word(0x31464d53U);
    word(static_cast<std::uint32_t>(state.glyphs.size()));
    const auto rows = state.next_y + state.row_height;
    word(rows);
    for (const auto &[key, entry] : state.glyphs) {
        word(std::get<1>(key));
        for (const auto v :
             {entry.plane.x, entry.plane.y, entry.atlas.x, entry.atlas.y, entry.atlas.width, entry.atlas.height}) {
            word(std::bit_cast<std::uint32_t>(v));
        }
    }
    data.insert(data.end(), state.bitmap.begin(),
                state.bitmap.begin() + static_cast<std::ptrdiff_t>(rows * state.width * 4));
    data.insert(data.end(), bytes.begin(), bytes.end());
    return data;
} catch (const std::bad_alloc &) {
    return std::unexpected(TextError::AllocationFailed);
}

std::expected<FontAtlas, TextError> FontAtlas::loadCooked(std::span<const std::byte> bytes) try {
    const auto invalid = std::unexpected(TextError::InvalidFont);
    if (bytes.size() < 12) {
        return invalid;
    }
    const auto word = [&] {
        std::uint32_t value = 0;
        for (unsigned i = 0; i < 4; ++i) {
            value |= std::to_integer<std::uint32_t>(bytes[i]) << (8 * i);
        }
        bytes = bytes.subspan(4);
        return value;
    };
    if (word() != 0x31464d53U) {
        return invalid;
    }
    const auto count = word();
    const auto rows = word();
    if (count == 0 || count > 4096 || rows == 0 || rows >= 1024 || bytes.size() <= count * 28U + rows * 4096U) {
        return invalid;
    }
    auto atlas = create(1024, 1024);
    if (!atlas) {
        return std::unexpected(atlas.error());
    }
    auto &state = *atlas->m_state;
    for (std::uint32_t i = 0; i < count; ++i) {
        const auto glyph = word();
        std::array<float, 6> values{};
        for (auto &v : values) {
            v = std::bit_cast<float>(word());
            if (!std::isfinite(v) || std::abs(v) > 4096.0F) {
                return invalid;
            }
        }
        const auto [left, top, x, y, w, h] = values;
        if (x < 0 || y < 0 || w < 0 || h < 0 || x + w > 1024 || y + h > static_cast<float>(rows) ||
            !state.glyphs.emplace(std::tuple{0U, glyph, 24U}, CachedGlyph{{left, top, w, h}, {x, y, w, h}}).second) {
            return invalid;
        }
    }
    std::copy_n(bytes.begin(), rows * 4096U, state.bitmap.begin());
    state.next_y = rows + 1;
    state.revision += count;
    if (!atlas->addFont(bytes.subspan(rows * 4096U)) ||
        std::get<1>(state.glyphs.rbegin()->first) >=
            static_cast<unsigned long>(state.faces.front()->face->num_glyphs)) {
        return invalid;
    }
    return atlas;
} catch (const std::bad_alloc &) {
    return std::unexpected(TextError::AllocationFailed);
}

FontAtlas::FontAtlas(std::unique_ptr<State> state) : m_state(std::move(state)) {}
FontAtlas::~FontAtlas() = default;
FontAtlas::FontAtlas(FontAtlas &&) noexcept = default;
FontAtlas &FontAtlas::operator=(FontAtlas &&) noexcept = default;

std::expected<FontAtlas, TextError> FontAtlas::create(std::uint32_t width, std::uint32_t height) {
    if (width < 8 || height < 8 || width > 4096 || height > 4096) {
        return std::unexpected(TextError::InvalidSize);
    }
    try {
        auto state = std::make_unique<State>(width, height);
        if (FT_Init_FreeType(&state->library) != 0) {
            return std::unexpected(TextError::InvalidFont);
        }
        return FontAtlas(std::move(state));
    } catch (const std::bad_alloc &) {
        return std::unexpected(TextError::AllocationFailed);
    }
}

std::expected<std::uint32_t, TextError> FontAtlas::addFont(std::span<const std::byte> data, long face_index) {
    if (data.empty() || data.size() > static_cast<std::size_t>(std::numeric_limits<FT_Long>::max()) || face_index < 0 ||
        m_state->faces.size() >= 32) {
        return std::unexpected(TextError::InvalidFont);
    }
    try {
        auto entry = std::make_unique<Face>();
        entry->bytes.assign(data.begin(), data.end());
        if (FT_New_Memory_Face(m_state->library, reinterpret_cast<const FT_Byte *>(entry->bytes.data()),
                               static_cast<FT_Long>(entry->bytes.size()), face_index, &entry->face) != 0 ||
            !FT_IS_SCALABLE(entry->face) || FT_Select_Charmap(entry->face, FT_ENCODING_UNICODE) != 0) {
            return std::unexpected(TextError::InvalidFont);
        }
        entry->font = hb_ft_font_create_referenced(entry->face);
        hb_ft_font_set_load_flags(entry->font, FT_LOAD_NO_BITMAP | FT_LOAD_NO_HINTING);
        const auto index = static_cast<std::uint32_t>(m_state->faces.size());
        m_state->faces.push_back(std::move(entry));
        return index;
    } catch (const std::bad_alloc &) {
        return std::unexpected(TextError::AllocationFailed);
    }
}

std::expected<ShapedText, TextError> FontAtlas::shape(std::string_view utf8, std::uint32_t pixels) {
    if (pixels == 0 || pixels > 256) {
        return std::unexpected(TextError::InvalidSize);
    }
    if (m_state->faces.empty()) {
        return std::unexpected(TextError::InvalidFont);
    }
    if (utf8.size() > 65536) {
        return std::unexpected(TextError::InvalidText);
    }

    try {
        struct Run {
            std::uint32_t font;
            std::size_t begin;
            std::size_t end;
        };
        std::vector<Run> runs;
        for (std::size_t offset = 0; offset < utf8.size();) {
            const auto scalar = decode(utf8, offset);
            if (!scalar || scalar->codepoint == '\r' || scalar->codepoint == '\n' || scalar->codepoint == 0) {
                return std::unexpected(TextError::InvalidText);
            }
            const auto font = m_state->faceFor(scalar->codepoint);
            if (runs.empty() || runs.back().font != font) {
                runs.push_back({font, offset, scalar->next});
            } else {
                runs.back().end = scalar->next;
            }
            offset = scalar->next;
        }
        ShapedText output;
        output.height = static_cast<float>(pixels);
        std::unique_ptr<hb_buffer_t, decltype(&hb_buffer_destroy)> buffer(hb_buffer_create(), hb_buffer_destroy);
        for (const auto &run : runs) {
            const auto &face = *m_state->faces[run.font];
            if (FT_Set_Pixel_Sizes(face.face, 0, pixels) != 0) {
                return std::unexpected(TextError::InvalidSize);
            }
            hb_ft_font_changed(face.font);
            const auto line_height = static_cast<float>(face.face->size->metrics.height) / 64.0F;
            output.height = std::max(output.height, line_height);
            hb_buffer_reset(buffer.get());
            hb_buffer_add_utf8(buffer.get(), utf8.data(), static_cast<int>(utf8.size()),
                               static_cast<unsigned>(run.begin), static_cast<int>(run.end - run.begin));
            hb_buffer_guess_segment_properties(buffer.get());
            hb_shape(face.font, buffer.get(), nullptr, 0);
            if (!hb_buffer_allocation_successful(buffer.get())) {
                return std::unexpected(TextError::AllocationFailed);
            }
            unsigned count = 0;
            const auto *infos = hb_buffer_get_glyph_infos(buffer.get(), &count);
            const auto *positions = hb_buffer_get_glyph_positions(buffer.get(), nullptr);
            for (unsigned index = 0; index < count; ++index) {
                const auto &info = infos[index];
                const auto &position = positions[index];
                const auto cached = m_state->cache(run.font, info.codepoint, pixels);
                if (!cached) {
                    return std::unexpected(cached.error());
                }
                auto bounds = cached->plane;
                bounds.x += output.advance + static_cast<float>(position.x_offset) / 64.0F;
                bounds.y += static_cast<float>(pixels) - static_cast<float>(position.y_offset) / 64.0F;
                output.glyphs.push_back({bounds, cached->atlas, info.codepoint, run.font, info.cluster});
                output.advance += static_cast<float>(position.x_advance) / 64.0F;
            }
        }
        return output;
    } catch (const std::bad_alloc &) {
        return std::unexpected(TextError::AllocationFailed);
    }
}

std::span<const std::byte> FontAtlas::rgba() const noexcept { return m_state->bitmap; }
std::uint32_t FontAtlas::width() const noexcept { return m_state->width; }
std::uint32_t FontAtlas::height() const noexcept { return m_state->height; }
std::uint64_t FontAtlas::revision() const noexcept { return m_state->revision; }

std::expected<std::vector<DrawQuad>, TextError> buildDrawList(const UIDocument &document, FontAtlas &atlas,
                                                              const StringTable *strings, const StringTable *fallback) {
    try {
        std::vector<DrawQuad> quads;
        for (ElementIndex index = 0; index < document.elements().size(); ++index) {
            const auto &element = document.elements()[index];
            const auto &view = document.views()[index];
            if (!view.visible || view.clip.width <= 0.0F || view.clip.height <= 0.0F) {
                continue;
            }
            if (view.background[3] > 0.0F) {
                quads.push_back({view.clip, {0.5F, 0.5F, 0.0F, 0.0F}, view.background});
            }
            const auto text = strings ? localize(element.text, *strings, fallback) : std::string_view(element.text);
            if (text.empty() || view.foreground[3] <= 0.0F) {
                continue;
            }
            if (!std::isfinite(view.font_size) || view.font_size < 1.0F || view.font_size > 256.0F) {
                return std::unexpected(TextError::InvalidSize);
            }
            const auto line = atlas.shape(text, static_cast<std::uint32_t>(std::round(view.font_size)));
            if (!line) {
                return std::unexpected(line.error());
            }
            const float baseline = view.bounds.y + std::max(0.0F, (view.bounds.height - line->height) * 0.5F);
            const float start = view.bounds.x + std::max(0.0F, (view.bounds.width - line->advance) * 0.5F);
            for (const auto &glyph : line->glyphs) {
                if (glyph.bounds.width == 0.0F || glyph.bounds.height == 0.0F) {
                    continue;
                }
                const auto x = glyph.bounds.x + start;
                const auto y = glyph.bounds.y + baseline;
                const auto left = std::max(x, view.clip.x);
                const auto top = std::max(y, view.clip.y);
                const auto right = std::min(x + glyph.bounds.width, view.clip.x + view.clip.width);
                const auto bottom = std::min(y + glyph.bounds.height, view.clip.y + view.clip.height);
                if (right > left && bottom > top) {
                    const auto width = right - left;
                    const auto height = bottom - top;
                    quads.push_back({{left, top, width, height},
                                     {glyph.atlas_pixels.x + left - x, glyph.atlas_pixels.y + top - y, width, height},
                                     view.foreground});
                }
            }
        }
        return quads;
    } catch (const std::bad_alloc &) {
        return std::unexpected(TextError::AllocationFailed);
    }
}

} // namespace star::ui
