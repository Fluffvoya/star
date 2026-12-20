#include "../src/workspace.hpp"
#include "editor-ui/editor_shell.hpp"
#include "editor/command.hpp"
#include "editor/file_io.hpp"
#include "test_support.hpp"

#ifdef STAR_GAME_MODULE_PATH
#include "fixtures/game-module/game_module_fixture.hpp"
#endif

using namespace star::editor;

namespace {

struct ProjectFiles {
    std::filesystem::path root =
        std::filesystem::temp_directory_path() / ("star-picker-" + star::Guid::generate().toString());

    ProjectFiles() { STAR_CHECK(std::filesystem::create_directory(root)); }

    ~ProjectFiles() {
        std::error_code ignored;
        std::filesystem::remove_all(root, ignored);
    }

    std::filesystem::path create(const std::filesystem::path &name, std::string_view settings = {}) const {
        const auto project = root / name / "sample.starproject";
        STAR_CHECK(writeEditorFile(project, "StarFile: Project\nVersion: 1\nName: Demo\n" + std::string(settings)));
        return project;
    }
};

} // namespace

STAR_TEST(projectSwitchPreservesUnsavedEditsAndOnlyReplacesTheDocumentOnSuccess) {
    ProjectFiles files;
    const auto first = files.create("first game", "StartupScene: Content/play.scene\n");
    const auto scene = first.parent_path() / "Content/play.scene";
    auto source = EditorDocument::createEmpty("Play").value();
    source->execute(std::make_unique<CreateObjectCommand>("Runner"));
    STAR_CHECK(source->save(scene));

    EditorShell shell;
    STAR_CHECK(shell.openProject(first));
    STAR_CHECK(shell.getProjectRoot() == first.parent_path());
    auto active = shell.getDocument();
    STAR_CHECK(active && active->getPath() == scene);
    STAR_CHECK(active->findSelected() && active->findSelected()->getName() == "Runner");

    const auto broken = files.create("broken", "StartupScene: Content/missing.scene\n");
    STAR_CHECK(!shell.openProject(broken));
    STAR_CHECK(!shell.openProject(scene));
    STAR_CHECK(shell.getDocument() == active);
    STAR_CHECK(shell.getProjectRoot() == first.parent_path());
    STAR_CHECK(shell.getRecentProjects().size() == 1);

    const auto next = files.create("empty");
    active->execute(std::make_unique<CreateObjectCommand>("Pending edit"));
    STAR_CHECK(!shell.openProject(next));
    STAR_CHECK(shell.getDocument() == active && active->isDirty() && active->canUndo());
    STAR_CHECK(active->save());
    std::weak_ptr<EditorDocument> previous = active;
    active.reset();
    STAR_CHECK(shell.openProject(next));
    STAR_CHECK(previous.expired());
    STAR_CHECK(shell.getProjectRoot() == next.parent_path());
    STAR_CHECK(shell.getDocument()->getName() == "Untitled");
    STAR_CHECK(shell.getDocument()->getPath().empty());
}

STAR_TEST(projectHistoryDoesNotRunModulesOrRestoreTrust) {
    ProjectFiles files;
    const auto project = files.create("native", "Modules: [missing.dll]\n");
    const auto history = files.root / "history.yaml";
    const auto bytes = project.generic_u8string();
    const std::string path(bytes.begin(), bytes.end());
    STAR_CHECK(writeEditorFile(history, "[false, \"relative.starproject\", \"" + path + "\", \"" + path + "\"]"));
    EditorShell shell;
    shell.enableProjectHistory(history);
    STAR_CHECK(!shell.getDocument());
    STAR_CHECK(shell.getRecentProjects().size() == 1 && shell.getRecentProjects().front() == project);
    const auto refused = shell.openProject(shell.getRecentProjects().front());
    STAR_CHECK(!refused && refused.error().message.contains("trust"));
    const auto trusted = shell.openProject(project, true);
    STAR_CHECK(!trusted && trusted.error().message.contains("missing.dll"));
    STAR_CHECK(!shell.getDocument());
    STAR_CHECK(shell.getProjectRoot().empty());
    const auto again = shell.openProject(project);
    STAR_CHECK(!again && again.error().message.contains("trust"));
}

STAR_TEST(projectHistorySurvivesRestartAndKeepsOnlyRecentSuccessfulProjects) {
    ProjectFiles files;
    const auto history = files.root / "history.yaml";
    STAR_CHECK(writeEditorFile(history, "[broken"));
    EditorShell shell;
    shell.enableProjectHistory(history);
    STAR_CHECK(shell.getRecentProjects().empty());
    for (int index = 0; index < 10; ++index) {
        STAR_CHECK(shell.openProject(files.create(std::to_string(index))));
    }
    STAR_CHECK(shell.getRecentProjects().size() == 8);
    const auto recent = shell.getRecentProjects()[3];
    STAR_CHECK(shell.openProject(recent.parent_path() / "." / recent.filename()));
    STAR_CHECK(!shell.openProject(files.root / "missing.starproject"));

    EditorShell restored;
    restored.enableProjectHistory(history);
    STAR_CHECK(!restored.getDocument());
    const auto entries = restored.getRecentProjects();
    STAR_CHECK(entries.size() == 8 && entries[0] == recent);
    STAR_CHECK(entries[1].parent_path().filename() == "9");
    STAR_CHECK(entries.back().parent_path().filename() == "2");
    STAR_CHECK(restored.openProject(entries[1]));
}

#ifdef STAR_GAME_MODULE_PATH
STAR_TEST(projectSwitchWithNativeModulesReleasesCopiesAndProtectsEarlierScene) {
    ProjectFiles files;
    const auto filename = "game" + std::filesystem::path(STAR_GAME_MODULE_PATH).extension().string();
    const auto modules = "Modules: [" + filename + "]\n";
    const auto project = files.create("native", "StartupScene: Content/entry.scene\n" + modules);
    const auto folder = project.parent_path();
    const auto bad = files.create("bad", modules);
    STAR_CHECK(std::filesystem::copy_file(STAR_GAME_MODULE_PATH, folder / filename));
    STAR_CHECK(std::filesystem::copy_file(STAR_FAILING_MODULE_PATH, bad.parent_path() / filename));
    STAR_CHECK(writeEditorFile(folder / "Content/entry.scene", R"(StarFile: Scene
Version: 1
GameObjects:
  - Guid: "00000000000000000000000000000001"
    Name: Runner
    Type: "game_fixture::Actor"
    Components:
      - {Type: "game_fixture::Score", value: 5}
)"));
    const auto images = [&] {
        int count = 0;
        for (const auto &entry : std::filesystem::recursive_directory_iterator(files.root)) {
            if (entry.path().filename().string().starts_with(".star-module-")) {
                ++count;
            }
        }
        return count;
    };
    EditorShell shell;
    STAR_CHECK(!shell.openProject(project));
    STAR_CHECK(images() == 0);
    STAR_CHECK(shell.openProject(project, true));
    STAR_CHECK(images() == 1);
    STAR_CHECK(shell.getDocument()->findSelected());
    STAR_CHECK(shell.getDocument()->findSelected()->tryGetComponent<game_fixture::Score>());
    STAR_CHECK(shell.getDocument()->findSelected()->tryGetComponent<game_fixture::Score>()->value == 6);
    for (int i = 0; i < 5; ++i) {
        std::weak_ptr<EditorDocument> original = shell.getDocument();
        STAR_CHECK(!shell.openProject(bad, true));
        STAR_CHECK(original.lock() == shell.getDocument());
        STAR_CHECK(shell.getDocument()->findSelected()->tryGetComponent<game_fixture::Score>()->value == 6);
        STAR_CHECK(images() == 1);
        STAR_CHECK(shell.openProject(project, true));
        STAR_CHECK(original.expired());
        STAR_CHECK(images() == 1);
    }
    STAR_CHECK(shell.openProject(files.create("fresh")));
    STAR_CHECK(images() == 0);
    STAR_CHECK(shell.getRecentProjects().size() == 2);
    STAR_CHECK(!shell.openProject(shell.getRecentProjects()[1]));
    STAR_CHECK(images() == 0);
}
#endif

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
    STAR_CHECK(!shell.registerPanel("Open Project", panel));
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
