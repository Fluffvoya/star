#pragma once

#include "ui/ui_document.hpp"

#include <cstddef>
#include <cstdint>
#include <map>
#include <memory>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace star::ui {

struct StringTable {
    std::string language;
    std::map<std::string, std::string, std::less<>> strings;
};

[[nodiscard]] STAR_UI_API std::expected<StringTable, UiError>
readStringTable(const serialization::ArchiveDocument &document);

[[nodiscard]] STAR_UI_API std::string_view localize(std::string_view text, const StringTable &table,
                                                    const StringTable *fallback = nullptr) noexcept;

enum class TextError { InvalidFont, InvalidText, InvalidSize, AtlasFull, AllocationFailed };

struct ShapedGlyph {
    Rect bounds;
    Rect atlas_pixels;
    std::uint32_t glyph = 0;
    std::uint32_t font = 0;
    std::uint32_t cluster = 0;
};

struct ShapedText {
    std::vector<ShapedGlyph> glyphs;
    float advance = 0.0F;
    float height = 0.0F;
};

class STAR_UI_API FontAtlas {
  public:
    // Includes a prewarmed MSDF atlas and font data for shaping and adding new glyphs.
    [[nodiscard]] static std::expected<std::vector<std::byte>, TextError> cookFont(std::span<const std::byte> bytes);
    [[nodiscard]] static std::expected<FontAtlas, TextError> loadCooked(std::span<const std::byte> bytes);
    [[nodiscard]] static std::expected<FontAtlas, TextError> create(std::uint32_t width = 1024,
                                                                    std::uint32_t height = 1024);
    ~FontAtlas();
    FontAtlas(FontAtlas &&) noexcept;
    FontAtlas &operator=(FontAtlas &&) noexcept;

    // Font files are copied and searched in insertion order for missing characters.
    [[nodiscard]] std::expected<std::uint32_t, TextError> addFont(std::span<const std::byte> bytes,
                                                                  long face_index = 0);
    // Single-direction shaping. Bounds are local to the line top and include the distance-field border.
    [[nodiscard]] std::expected<ShapedText, TextError> shape(std::string_view utf8, std::uint32_t pixels);
    [[nodiscard]] std::span<const std::byte> rgba() const noexcept;
    [[nodiscard]] std::uint32_t width() const noexcept;
    [[nodiscard]] std::uint32_t height() const noexcept;
    [[nodiscard]] std::uint64_t revision() const noexcept;

  private:
    struct State;
    explicit FontAtlas(std::unique_ptr<State> state);
    std::unique_ptr<State> m_state;
};

struct DrawQuad {
    Rect bounds;
    Rect atlas_pixels;
    Color color;
};

// Builds ordered background and glyph quads from the latest layout.
[[nodiscard]] STAR_UI_API std::expected<std::vector<DrawQuad>, TextError>
buildDrawList(const UIDocument &document, FontAtlas &atlas, const StringTable *strings = nullptr,
              const StringTable *fallback = nullptr);

} // namespace star::ui
