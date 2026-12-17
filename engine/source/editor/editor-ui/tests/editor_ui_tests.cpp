#include "../src/workspace.hpp"
#include "editor-ui/editor_shell.hpp"
#include "test_support.hpp"

using namespace star::editor;

STAR_TEST(layoutRejectsInvalidTrees) {
    auto studio = LayoutParser(studioLayout).parse();
    STAR_CHECK(studio);
    STAR_CHECK(studio->kind == DockLayout::Kind::Row);
    STAR_CHECK(studio->percent == 76);
    STAR_CHECK(studio->children[0].contains("Scene"));
    STAR_CHECK(!studio->children[1].contains("Scene"));
    STAR_CHECK(!LayoutParser(std::string(65537, ' ')).parse());
    std::string deep;
    for (int i = 0; i < 14; ++i)
        deep += R"(<row first="40">)";
    deep += R"(<tabs><panel id="Scene"/></tabs>)";
    for (int i = 0; i < 14; ++i)
        deep += "<tabs><panel id=\"" + std::to_string(i) + "\"/></tabs></row>";
    STAR_CHECK(!LayoutParser(deep).parse());
    STAR_CHECK(LayoutParser(reviewLayout).parse());
    for (auto bad : {"", "<tabs/>", "<tabs></tabs>", R"(<tabs><panel id="Scene"/><panel id="Scene"/></tabs>)",
                     R"(<row first="99"><tabs><panel id="Scene"/></tabs><tabs><panel id="Inspector"/></tabs></row>)",
                     R"(<tabs><panel id="Scene"/></tabs>extra)",
                     R"(<column first="50"><tabs><panel id="Scene"/></tabs></column>)"}) {
        STAR_CHECK(!LayoutParser(bad).parse());
    }
}

STAR_TEST(extensionPanelLifecycle) {
    EditorShell shell;
    auto panel = [](PanelUi &, EditorDocument *, const EditorShellStatus &) {};
    constexpr auto layout = R"(<tabs><panel id="Metrics"/></tabs>)";
    STAR_CHECK(!shell.applyLayout(layout));
    STAR_CHECK(!shell.registerPanel("Scene", panel));
    STAR_CHECK(!shell.registerPanel("Metrics##Scene", panel));
    STAR_CHECK(!shell.registerPanel(" ", panel));
    STAR_CHECK(!shell.registerPanel("Metrics", {}));
    STAR_CHECK(shell.registerPanel("Metrics", panel));
    STAR_CHECK(!shell.registerPanel("Metrics", panel));
    STAR_CHECK(shell.applyLayout(layout));
    STAR_CHECK(shell.unregisterPanel("Metrics"));
    STAR_CHECK(!shell.unregisterPanel("Metrics"));
    STAR_CHECK(!shell.applyLayout(layout));
    STAR_CHECK(shell.applyLayout(studioLayout));
}
