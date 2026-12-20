#include "native_project.hpp"

#include "../module_schema.hpp"
#include "editor/project.hpp"
#include "platform/dynamic_library.hpp"

#include <SDL3/SDL_filesystem.h>

#include <algorithm>
#include <array>
#include <fstream>
#include <iostream>
#include <stdexcept>

namespace star::tool {
namespace {

namespace fs = std::filesystem;
using editor::EditorProject;
constexpr auto module_path = "Build/native/star-project-module" STAR_MODULE_SUFFIX;

fs::path binaryDirectory() {
    const auto *base = SDL_GetBasePath();
    if (!base) {
        throw std::runtime_error("Cannot locate Star tools");
    }
    return pathFromUtf8(base);
}

std::string readTemplate(const fs::path &name) {
    const auto path = binaryDirectory() / "star-package/templates" / name;
    std::ifstream file(path, std::ios::binary);
    std::string contents(std::istreambuf_iterator<char>{file}, {});
    if (file.bad() || contents.empty()) {
        throw std::runtime_error("Cannot read template " + utf8Path(path));
    }
    return contents;
}

void replaceToken(std::string &text, std::string_view token, std::string_view value) {
    for (auto pos = text.find(token); pos != std::string::npos; pos = text.find(token, pos + value.size())) {
        text.replace(pos, token.size(), value);
    }
}

struct Staging {
    fs::path path;
    explicit Staging(const fs::path &parent) : path(parent / (".star-new-" + Guid::generate().toString())) {
        if (!fs::create_directory(path)) {
            throw std::runtime_error("Cannot stage project files");
        }
    }
    Staging(const Staging &) = delete;
    Staging &operator=(const Staging &) = delete;
    ~Staging() {
        std::error_code ignored;
        fs::remove_all(path, ignored);
    }

    void write(const fs::path &relative, std::string_view bytes) const {
        const auto file = path / relative;
        fs::create_directories(file.parent_path());
        std::ofstream out(file, std::ios::binary);
        out.write(bytes.data(), static_cast<std::streamsize>(bytes.size()));
        out.close();
        if (!out) {
            throw std::runtime_error("Cannot write staged file " + utf8Path(file));
        }
    }
};

bool upper(char ch) { return ch >= 'A' && ch <= 'Z'; }
bool lower(char ch) { return ch >= 'a' && ch <= 'z'; }
bool alphanumeric(char ch) { return upper(ch) || lower(ch) || (ch >= '0' && ch <= '9'); }

void addType(const fs::path &root, bool component, std::string_view name) {
    if (name.empty() || !upper(name.front()) || !std::ranges::all_of(name, alphanumeric)) {
        throw std::runtime_error("Expected an UpperCamelCase C++ type name");
    }
    std::string stem;
    for (std::size_t i = 0; i < name.size(); ++i) {
        const auto ch = name[i];
        if (upper(ch) && i && (!upper(name[i - 1]) || (i + 1 < name.size() && lower(name[i + 1])))) {
            stem += '_';
        }
        stem += upper(ch) ? static_cast<char>(ch - 'A' + 'a') : ch;
    }
    const auto file = stem + ".hpp";
    if (fs::exists(root / "objects" / file) || fs::exists(root / "components" / file)) {
        throw std::runtime_error("Type already exists: " + file);
    }
    auto content = readTemplate(component ? "component.hpp.in" : "object.hpp.in");
    replaceToken(content, "%TYPE%", name);
    replaceToken(content, "%STEM%", stem);
    const auto directory = root / (component ? "components" : "objects");
    if (fs::is_symlink(directory)) {
        throw std::runtime_error("Refusing to add a type through a symbolic link");
    }
    fs::create_directories(directory);
    // Exclusive creation also protects files added since the initial collision check.
    const auto path = directory / file;
    std::ofstream out(path, std::ios::binary | std::ios::noreplace);
    if (!out) {
        throw std::runtime_error("Cannot create " + utf8Path(path));
    }
    out.write(content.data(), static_cast<std::streamsize>(content.size()));
    out.close();
    if (!out) {
        std::error_code ignored;
        fs::remove(path, ignored);
        throw std::runtime_error("Cannot write " + utf8Path(path));
    }
}

std::shared_ptr<EditorProject> openProject(const fs::path &path) {
    auto project = EditorProject::open(path);
    if (!project) {
        throw std::runtime_error(project.error().message);
    }
    return *project;
}

void createProject(const fs::path &path, std::string_view kind) {
    const auto root = path.parent_path();
    const auto name = utf8Path(path.stem());
    if (name.empty() || !alphanumeric(name.front()) ||
        !std::ranges::all_of(name, [](char ch) { return alphanumeric(ch) || ch == '-' || ch == '_'; })) {
        throw std::runtime_error("Use a project name with ASCII letters, digits, hyphens or underscores");
    }
    if (fs::exists(root) && (!fs::is_directory(root) || !fs::is_empty(root))) {
        throw std::runtime_error("Choose a new or empty project directory: " + utf8Path(root));
    }
    fs::create_directories(root);
    Staging temp(root);
    const auto source = temp.path / "source";
    auto game = readTemplate("game.hpp.in");
    replaceToken(game, "%PROJECT%", name);
    replaceToken(game, "%ID%", Guid::generate().toString().substr(0, 16));
    temp.write("source/game.hpp", game);
    for (const auto *file : {"CMakeLists.txt", "module.cpp.in"}) {
        temp.write(fs::path("source") / file, readTemplate(file));
    }
    if (kind == "empty") {
        temp.write("Content/start.scene", readTemplate("start.scene"));
    } else {
        addType(source, true, "Steps");
        temp.write("source/objects/runner.hpp", readTemplate("runner.hpp"));
        auto drop = readTemplate("drop.scene.in");
        const bool flat = kind == "2d";
        replaceToken(drop, "%DIM%", flat ? "2D" : "3D");
        replaceToken(drop, "%SHAPE%", flat ? "CircleCollider2D" : "SphereCollider3D");
        replaceToken(drop, "%EXTENTS%", flat ? "{x: 4, y: 0.5}" : "{x: 4, y: 0.5, z: 4}");
        replaceToken(drop, "%FLOOR%", Guid::generate().toString());
        replaceToken(drop, "%BALL%", Guid::generate().toString());
        temp.write("Content/start.scene", drop);
    }
    temp.write("Content/start.scene.meta", readTemplate("start.scene.meta"));
    const auto descriptor = temp.path / path.filename();
    temp.write(path.filename(), readTemplate("starter.starproject"));
    const auto project = openProject(descriptor);
    auto settings = project->getSettings();
    settings.name = name;
    settings.modules = {module_path};
    settings.build_directory = "Build/native";
    settings.build_configuration = STAR_SDK_CONFIGURATION;
    if (auto saved = project->save(std::move(settings)); !saved) {
        throw std::runtime_error(saved.error().message);
    }
    temp.write(".gitignore", "/Build/\n/Intermediate/\n/Saved/\n");
    // Publish the descriptor last. Roll back only entries created by this operation.
    std::array entries{fs::path{"source"}, fs::path{"Content"}, fs::path{".gitignore"}, path.filename()};
    std::size_t published = 0;
    try {
        for (const auto &entry : entries) {
            if (fs::exists(root / entry)) {
                throw std::runtime_error("Project directory changed during creation");
            }
            fs::rename(temp.path / entry, root / entry);
            ++published;
        }
    } catch (...) {
        while (published) {
            const auto &entry = entries[--published];
            std::error_code ignored;
            fs::rename(root / entry, temp.path / entry, ignored);
        }
        throw;
    }
}

void buildModule(const EditorProject &project, fs::path sdk) {
    if (sdk.empty()) {
        sdk = (binaryDirectory() / "../sdk").lexically_normal();
        if (fs::is_regular_file(sdk / "lib/cmake/StarEngine/StarEngineConfig.cmake")) {
            sdk /= "lib/cmake/StarEngine";
        }
    }
    if (!fs::is_regular_file(sdk / "StarEngineConfig.cmake")) {
        throw std::runtime_error("Missing StarEngineConfig.cmake in " + utf8Path(sdk) + " (use --sdk <config-dir>)");
    }
    const auto build = utf8Path(project.resolve("Build/native"));
    if (!runProcess(std::array<std::string, 9>{"cmake", "-S", utf8Path(project.resolve("source")), "-B", build, "-G",
                                               "Ninja", "-DCMAKE_BUILD_TYPE=" STAR_SDK_CONFIGURATION,
                                               "-DStarEngine_DIR=" + utf8Path(fs::absolute(sdk))})) {
        throw std::runtime_error("Check CMake, Ninja, the compiler and the SDK configuration");
    }
    if (!runProcess(std::array<std::string, 5>{"cmake", "--build", build, "--target", "star-project-module"}) ||
        !fs::is_regular_file(project.resolve(module_path))) {
        throw std::runtime_error("Game module build failed");
    }
}

} // namespace

void checkPackageModules(const fs::path &launcher, std::span<const fs::path> modules, bool native) {
    std::string schema;
    std::string names;
    for (const auto &path : modules) {
        auto library = DynamicLibrary::open(path);
        if (!library) {
            throw std::runtime_error("Cannot open " + utf8Path(path) + ": " + library.error().message);
        }
        const auto entry = library->findFunction(game_module_entry);
        if (!entry) {
            throw std::runtime_error("Missing descriptor in " + utf8Path(path));
        }
        std::string_view revision;
        if (const auto symbol = library->findFunction("StarProjectRevision")) {
            const auto *text = reinterpret_cast<const char *(*)() noexcept>(*symbol)();
            if (!text || !*text) {
                throw std::runtime_error("Invalid module revision in " + utf8Path(path));
            }
            revision = text;
        } else if (native) {
            throw std::runtime_error("Rebuild with the versioned template: " + utf8Path(path));
        }
        const auto *descriptor = reinterpret_cast<GetGameModuleDescriptor>(*entry)();
        schema += moduleSchema(descriptor, revision);
        names += " " + std::string(descriptor->name);
    }
    Staging temp(launcher.parent_path());
    temp.write("modules.txt", schema);
    if (!runProcess(
            std::array<std::string, 3>{utf8Path(launcher), "--check-modules", utf8Path(temp.path / "modules.txt")})) {
        throw std::runtime_error("Cook and Shipping module mismatch (revision, types or fields):" + names);
    }
}

int nativeProject(std::string_view command, std::span<char *> args) try {
    const std::string_view flag = args.size() == 4 ? args[2] : "";
    const std::string_view value = args.size() == 4 ? args[3] : "";
    const bool valid =
        command == "new"
            ? (args.size() == 2 || (flag == "--template" && (value == "empty" || value == "2d" || value == "3d")))
        : command == "add" ? ((flag == "--object" || flag == "--component") && !value.empty())
                           : (args.size() == 2 || (flag == "--sdk" && !value.empty()));
    if (!valid || std::string_view(args[0]) != "--project" || !args[1][0]) {
        std::cerr << "Usage: star new --project <file.starproject> [--template empty|2d|3d]\n"
                     "       star add --project <file.starproject> --object|--component <TypeName>\n"
                     "       star build --project <file.starproject> [--sdk <config-dir>]\n";
        return 2;
    }
    const auto path = fs::absolute(pathFromUtf8(args[1])).lexically_normal();
    if (path.extension() != ".starproject") {
        throw std::runtime_error("Expected a .starproject file");
    }
    if (command == "new") {
        createProject(path, value.empty() ? "empty" : value);
    } else {
        const auto project = openProject(path);
        const auto &settings = project->getSettings();
        const auto source = project->resolve("source");
        if (project->hasVersionMismatch() || settings.modules.size() != 1 || settings.modules.front() != module_path ||
            settings.build_directory != "Build/native" || settings.build_configuration != STAR_SDK_CONFIGURATION ||
            fs::is_symlink(source) || !fs::is_regular_file(source / "module.cpp.in")) {
            throw std::runtime_error("Expected a native project created with this Star SDK");
        }
        if (command == "add") {
            addType(source, flag == "--component", value);
        } else {
            buildModule(*project, pathFromUtf8(value));
        }
    }
    std::cout << "Completed " << command << " for " << utf8Path(path) << '\n';
    return 0;
} catch (const std::exception &error) {
    std::cerr << error.what() << '\n';
    return 1;
}

} // namespace star::tool
