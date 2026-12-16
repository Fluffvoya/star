#include "test_support.hpp"

#include "ui/ui_text.hpp"

#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iterator>

namespace {
using namespace star;
using namespace star::ui;

void addFont(FontAtlas &atlas, const std::filesystem::path &path) {
    std::ifstream font(path, std::ios::binary);
    STAR_CHECK(font);
    const std::vector<char> bytes{std::istreambuf_iterator<char>(font), {}};
    STAR_CHECK(atlas.addFont(std::as_bytes(std::span(bytes))));
}

STAR_TEST(cookedFontKeepsPrewarmedGlyphsAndSupportsNewSizes) {
    std::ifstream font(STAR_UI_TEST_FONT, std::ios::binary);
    const std::vector<char> bytes{std::istreambuf_iterator<char>(font), {}};
    const auto cooked = FontAtlas::cookFont(std::as_bytes(std::span(bytes)));
    STAR_CHECK(cooked);
    auto atlas = FontAtlas::loadCooked(*cooked);
    STAR_CHECK(atlas);
    const auto revision = atlas->revision();
    STAR_CHECK(atlas->shape("Star", 24) && revision == atlas->revision());
    STAR_CHECK(atlas->shape("Star", 32) && revision < atlas->revision());
    STAR_CHECK(!FontAtlas::loadCooked(std::span(*cooked).first(20)));
    auto corrupted = *cooked;
    for (std::size_t i = 12; i < 16; ++i) {
        corrupted[i] = std::byte{0xff};
    }
    STAR_CHECK(!FontAtlas::loadCooked(corrupted));
}

STAR_TEST(uiStringTableLoadsAndResolvesWithFallback) {
    const auto yaml = serialization::readYaml(R"(
Type: StringTable
Properties:
  Language: zh-CN
  Strings: {start: "开始"}
)");
    STAR_CHECK(yaml);
    const auto chinese = readStringTable(*yaml);
    STAR_CHECK(chinese);
    const StringTable english{"en", {{"back", "Back"}}};
    STAR_CHECK(localize("@start", *chinese, &english) == "开始");
    STAR_CHECK(localize("@back", *chinese, &english) == "Back");
    STAR_CHECK(localize("@missing", *chinese, &english) == "@missing");
    STAR_CHECK(localize("Plain", *chinese) == "Plain");
}

STAR_TEST(uiTextCreatesAndReusesDistanceGlyphs) {
    auto atlas = FontAtlas::create(256, 256);
    STAR_CHECK(atlas);
    addFont(*atlas, STAR_UI_TEST_FONT);
    const auto before = atlas->revision();
    const auto shaped = atlas->shape("AV fi", 22);
    STAR_CHECK(shaped && shaped->advance > 20.0F && atlas->revision() > before);
    STAR_CHECK(!shaped->glyphs.empty() && shaped->glyphs.front().atlas_pixels.width > 0.0F);
    const auto after = atlas->revision();
    STAR_CHECK(atlas->shape("AV fi", 22) && atlas->revision() == after);
    STAR_CHECK(!atlas->shape("\xf4\x90\x80\x80", 22));
    STAR_CHECK(!atlas->shape("text", 0));

    Element text;
    text.type = ElementType::Text;
    text.text = "AV fi";
    text.style.foreground = Color{1, 1, 1, 1};
    text.style.font_size = 22.0F;
    auto doc = UIDocument::create({text});
    STAR_CHECK(doc && doc->layout({200.0F, 100.0F}));
    const auto quads = buildDrawList(*doc, *atlas);
    STAR_CHECK(quads && quads->size() >= 3 && atlas->revision() == after);
}

STAR_TEST(uiTextShapesCjkWithConfiguredFallback) {
    const auto *fallback = std::getenv("STAR_TEST_CJK_FONT");
    if (fallback == nullptr) {
        return;
    }
    auto atlas = FontAtlas::create(256, 256);
    STAR_CHECK(atlas);
    addFont(*atlas, STAR_UI_TEST_FONT);
    addFont(*atlas, fallback);
    const auto shaped = atlas->shape("Play 开始", 24);
    STAR_CHECK(shaped && shaped->glyphs.size() == 7 && shaped->glyphs.front().font == 0);
    const auto &last = shaped->glyphs.back();
    STAR_CHECK(last.font == 1 && last.glyph != 0 && last.cluster == 8 && last.atlas_pixels.height > 0.0F);
}

} // namespace
