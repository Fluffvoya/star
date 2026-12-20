#include "../src/build_diagnostic.hpp"
#include "test_support.hpp"

#include <chrono>
#include <filesystem>
#include <fstream>
#include <string>

namespace {

namespace fs = std::filesystem;
using namespace star::editor;

struct Sources {
    const fs::path folder =
        fs::temp_directory_path() /
        ("star-diagnostics-" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    const fs::path root = folder / "Game (test)";
    const fs::path build = root / "Build/native";
    const fs::path file = root / u8"source/角色 & runner.hpp";

    Sources() {
        STAR_CHECK(fs::create_directory(folder));
        fs::create_directories(build);
        fs::create_directories(file.parent_path());
        std::ofstream(file, std::ios::binary) << "\xEF\xBB\xBF" << "first\r\nsecond\r\nthird";
    }

    ~Sources() {
        std::error_code ignored;
        fs::remove_all(folder, ignored);
    }
};

STAR_TEST(msvcAndClangBuildDiagnostics) {
    const auto msvc =
        parseBuildDiagnostic(R"(  D:\My game (2)\a.hpp(21, 7) : error C2065: 'x': undeclared identifier)");
    STAR_CHECK(msvc && !msvc->warning && msvc->line == 21 && msvc->column == 7);
    STAR_CHECK(msvc->file == R"(D:\My game (2)\a.hpp)");
    const auto warning = parseBuildDiagnostic(R"("src/name with space.cpp"(7): warning C4100: unused)");
    STAR_CHECK(warning && warning->warning && warning->line == 7 && !warning->column);
    STAR_CHECK(warning->file == "src/name with space.cpp");
    const auto clang = parseBuildDiagnostic("C:/code/base.hpp:19:4: fatal error: include not found");
    STAR_CHECK(clang && !clang->warning && clang->file == "C:/code/base.hpp" && clang->line == 19 &&
               clang->column == 4);
    const auto relative = parseBuildDiagnostic("../../source/a.cpp:9: warning: unused variable");
    STAR_CHECK(relative && relative->warning && relative->line == 9 && !relative->column);
    STAR_CHECK(relative->file == "../../source/a.cpp");
    const auto drive = parseBuildDiagnostic("C:/src/game.cpp:10: error: invalid type");
    STAR_CHECK(drive && drive->file == "C:/src/game.cpp");
    STAR_CHECK(parseBuildDiagnostic("game.hpp(8): fatal error C1083: missing header"));
    const auto localized = parseBuildDiagnostic("source/角色.hpp(7): 错误 C2065: 未声明的标识符");
    STAR_CHECK(localized && !localized->warning && localized->file == u8"source/角色.hpp");
}

STAR_TEST(buildDiagnosticsIgnoreMalformedCoordinatesAndOrdinaryLogs) {
    for (const auto *message : {"CMake Error at CMakeLists.txt:1", "file.cpp(0): error C1000", "file.cpp(1,): error C1",
                                "file.cpp(-1): error C1", "file.cpp(4,7,2): error C1", "file.cpp(7): no build errors",
                                "file.cpp:0:2: error: test", "file.cpp:1:0: warning: test", "(1): error C1",
                                "file.cpp:4294967296: error: overflow", "ninja: error: build stopped",
                                "bad\nfile.cpp(10): error C1", "wrong.cpp(42x): error C1000"}) {
        STAR_CHECK(!parseBuildDiagnostic(message));
    }
}

STAR_TEST(buildDiagnosticsResolveOnlyProjectSources) {
    Sources files;
    const auto canonical = fs::canonical(files.file);
    STAR_CHECK(resolveDiagnosticFile(files.root, files.build, files.file) == canonical);
    STAR_CHECK(resolveDiagnosticFile(files.root, files.build, files.file.lexically_relative(files.root)) == canonical);
    STAR_CHECK(resolveDiagnosticFile(files.root, files.build, files.file.lexically_relative(files.build)) == canonical);
    const auto outside = files.folder / "Game (test)-other.cpp";
    std::ofstream(outside) << "outside";
    std::ofstream(files.root / "app.exe") << "not a source";
    STAR_CHECK(!resolveDiagnosticFile(files.root, files.build, outside));
    STAR_CHECK(!resolveDiagnosticFile(files.root, files.build, outside.lexically_relative(files.build)));
    STAR_CHECK(!resolveDiagnosticFile(files.root, files.build, "app.exe"));
    STAR_CHECK(!resolveDiagnosticFile(files.root, files.build, "missing.hpp"));
    STAR_CHECK(!resolveDiagnosticFile(files.root, files.build, "app.exe:stream.cpp"));
    STAR_CHECK(!resolveDiagnosticFile(files.root, files.build, R"(\\server\share\file.cpp)"));
    STAR_CHECK(!resolveDiagnosticFile(files.root, files.build, R"(\\?\C:\outside.hpp)"));
    STAR_CHECK(!readSourcePreview(files.root, {outside, 1}));
    fs::remove(files.file);
    STAR_CHECK(!readSourcePreview(files.root, {canonical, 1}));
    std::error_code error;
    fs::create_symlink(outside, files.file, error);
    if (!error) {
        STAR_CHECK(!resolveDiagnosticFile(files.root, files.build, files.file));
        STAR_CHECK(!readSourcePreview(files.root, {canonical, 1}));
    }
}

STAR_TEST(sourcePreviewHighlightsTheRequestedLineAndBoundsItsContext) {
    Sources files;
    auto source = readSourcePreview(files.root, {files.file, 2, 9});
    STAR_CHECK(source && source->first_line == 1 && source->highlight == 2);
    STAR_CHECK(source->location.ends_with(":2:9"));
    STAR_CHECK(source->lines.size() == 3 && source->lines[0] == "first" && source->lines[1] == "second" &&
               source->lines[2] == "third");
    STAR_CHECK(!readSourcePreview(files.root, {files.file, 4}));
    STAR_CHECK(!readSourcePreview(files.root, {files.file, 0}));
    {
        std::ofstream stream(files.file);
        for (int line = 1; line <= 100; ++line) {
            stream << line << '\n';
        }
    }
    source = readSourcePreview(files.root, {files.file, 65});
    STAR_CHECK(source && source->first_line == 53 && source->highlight == 65 && source->lines.size() == 25);
    STAR_CHECK(source->lines[source->highlight - source->first_line] == "65");
    std::ofstream(files.file, std::ios::binary) << std::string(4095, 'a') << "角色";
    source = readSourcePreview(files.root, {files.file, 1});
    STAR_CHECK(source && source->lines.front() == std::string(4095, 'a') + " ...");
    std::ofstream(files.file, std::ios::binary) << "binary" << '\0' << "data";
    STAR_CHECK(!readSourcePreview(files.root, {files.file, 1}));
    fs::resize_file(files.file, 4 * 1024 * 1024 + 1);
    STAR_CHECK(!readSourcePreview(files.root, {files.file, 1}));
}

} // namespace
