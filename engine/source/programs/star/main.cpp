#include "asset/game_manifest.hpp"
#include "asset/pak.hpp"
#include "editor/file_io.hpp"
#include "editor/project_cook.hpp"
#include "native_project.hpp"
#include "serialization/archive.hpp"

#include <SDL3/SDL_filesystem.h>
#include <SDL3/SDL_process.h>

#include <algorithm>
#include <array>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <map>
#include <optional>
#include <span>
#include <string>
#include <string_view>

namespace {

using namespace star;
using namespace star::editor;
using serialization::ArchiveValue;
using serialization::PlainScalar;

constexpr std::array platform_names{std::string_view{"windows"}, std::string_view{"linux"}, std::string_view{"macos"}};

struct Options {
    std::filesystem::path project;
    std::string_view platform;
    std::string_view configuration;
};

std::optional<Options> parseOptions(std::span<char *> args) {
    if (args.size() != 7 || std::string_view(args.front()) != "cook") {
        return std::nullopt;
    }
    Options options;
    for (std::size_t i = 1; i < args.size(); i += 2) {
        const std::string_view flag = args[i];
        const std::string_view value = args[i + 1];
        if (value.empty()) {
            return std::nullopt;
        }
        if (flag == "--project" && options.project.empty()) {
            options.project = value;
        } else if (flag == "--platform" && options.platform.empty()) {
            options.platform = value;
        } else if (flag == "--config" && options.configuration.empty()) {
            options.configuration = value;
        } else {
            return std::nullopt;
        }
    }
    return options;
}

std::expected<void, std::string> writeCookedProject(const CookedProject &cooked, const ProjectSettings &settings,
                                                    const std::filesystem::path &output, std::string_view platform) {
    std::error_code error;
    std::filesystem::create_directories(output.parent_path(), error);
    const auto staging = output.parent_path() / (".cook-" + Guid::generate().toString());
    if (error || !std::filesystem::create_directory(staging, error)) {
        return std::unexpected("Cannot create Cook staging directory: " + error.message());
    }
    struct Cleanup {
        const std::filesystem::path &path;
        bool preserve = false;
        ~Cleanup() {
            if (!preserve) {
                std::error_code ignored;
                std::filesystem::remove_all(path, ignored);
            }
        }
    } cleanup{staging};

    const auto prepared = staging / "Cooked";
    ArchiveValue::Mapping registry;
    std::map<std::string, std::size_t> type_sizes;
    std::vector<PakInputAsset> pak_assets;
    pak_assets.reserve(cooked.assets.size() + 2);
    for (const auto &[guid, asset] : cooked.assets) {
        const auto id = guid.toString();
        const std::string filename = id + ".bin";
        const std::string_view bytes{reinterpret_cast<const char *>(asset.bytes.data()), asset.bytes.size()};
        const auto written = writeEditorFile(prepared / filename, bytes);
        if (!written) {
            return std::unexpected(written.error().message);
        }
        ArchiveValue::Sequence dependencies;
        const auto &asset_dependencies = cooked.plan.reachable.at(guid).dependencies;
        for (const auto dependency : asset_dependencies) {
            dependencies.push_back({dependency.toString()});
        }
        pak_assets.push_back({guid, asset.type, asset.bytes, asset_dependencies});
        type_sizes[asset.type] += asset.bytes.size();
        registry.emplace(id,
                         ArchiveValue{ArchiveValue::Mapping{{"Type", {asset.type}},
                                                            {"File", {filename}},
                                                            {"Size", {PlainScalar{std::to_string(asset.bytes.size())}}},
                                                            {"Dependencies", {std::move(dependencies)}}}});
    }
    std::map<Guid, std::string> binaries;
    if (!cooked.shader_variants.empty()) {
        std::vector<ShaderBinary> modules;
#if defined(STAR_PACKAGE_SPIRV)
        if (platform != "macos") {
            modules.assign(forward_spirv.begin(), forward_spirv.end());
        }
#endif
#if defined(STAR_PACKAGE_DXIL)
        if (platform == "windows") {
            modules.insert(modules.end(), native_scene_shaders.begin(), native_scene_shaders.end());
        }
#endif
#if defined(STAR_PACKAGE_MSL)
        if (platform == "macos") {
            modules.assign(native_scene_shaders.begin(), native_scene_shaders.end());
        }
#endif
        if (modules.empty() && (type_sizes.contains("StaticModel") || type_sizes.contains("SkinnedModel"))) {
            return std::unexpected("No scene shaders configured for the requested platform");
        }
        const auto *base = SDL_GetBasePath();
        if (!base) {
            return std::unexpected("Cannot locate compiled shaders");
        }
        const auto directory =
            std::filesystem::path(std::u8string_view(reinterpret_cast<const char8_t *>(base))) / "star-package";
        for (const auto &[guid, stem] : modules) {
            const bool spirv = stem.ends_with(".spv");
            const bool metal = platform == "macos";
            const std::string_view type = spirv ? "SPIRV" : metal ? "MSL" : "DXIL";
            const auto name = std::string(stem) + (spirv ? "" : metal ? ".metal" : ".dxil");
            std::ifstream input(directory / name, std::ios::binary);
            auto &data = binaries[guid];
            data.assign(std::istreambuf_iterator<char>(input), std::istreambuf_iterator<char>());
            if (input.bad() || data.size() < 20 ||
                (spirv && (data.size() % 4 != 0 || !data.starts_with("\x03\x02\x23\x07"))) ||
                (type == "DXIL" && !data.starts_with("DXBC")) || (metal && !data.contains("metal_stdlib"))) {
                return std::unexpected("Missing or invalid compiled shader " + std::string(name));
            }
            const auto filename = guid.toString() + ".bin";
            if (cooked.assets.contains(guid) || !writeEditorFile(prepared / filename, data)) {
                return std::unexpected("Cannot register compiled shader " + std::string(name));
            }
            pak_assets.push_back({guid, type, std::as_bytes(std::span(data)), {}});
            type_sizes[std::string(type)] += data.size();
            registry.emplace(guid.toString(),
                             ArchiveValue{ArchiveValue::Mapping{{"Type", {std::string(type)}},
                                                                {"File", {filename}},
                                                                {"Size", {PlainScalar{std::to_string(data.size())}}},
                                                                {"Dependencies", {ArchiveValue::Sequence{}}}}});
        }
    }
    ArchiveValue::Sequence unreferenced;
    for (const auto guid : cooked.plan.unreferenced) {
        unreferenced.push_back({guid.toString()});
    }
    ArchiveValue::Mapping size_report;
    for (const auto &[type, size] : type_sizes) {
        size_report.emplace(type, ArchiveValue{PlainScalar{std::to_string(size)}});
    }
    const auto yaml =
        serialization::writeYamlValue({ArchiveValue::Mapping{{"Version", {PlainScalar{"1"}}},
                                                             {"GameVersion", {settings.game_version}},
                                                             {"Assets", {std::move(registry)}},
                                                             {"UncompressedBytesByType", {std::move(size_report)}},
                                                             {"Unreferenced", {std::move(unreferenced)}}}});
    if (!yaml) {
        return std::unexpected("Cannot serialize cooked asset registry");
    }
    if (const auto written = writeEditorFile(prepared / "asset-registry.yaml", *yaml); !written) {
        return std::unexpected(written.error().message);
    }
    const auto variants = writeShaderVariants(cooked.shader_variants);
    if (!variants) {
        return std::unexpected("Cannot serialize the shader variant manifest");
    }
    pak_assets.push_back({shader_variant_manifest_guid, "ShaderVariants", *variants, {}});
    const std::array roots{cooked.plan.startup_scene};
    const auto manifest = serialization::writeBinary({"star::GameManifest", 1,
        {{"Name", {settings.name}}, {"StartupScene", {roots[0].toString()}}, {"GameVersion", {settings.game_version}}}});
    if (!manifest) {
        return std::unexpected("Cannot serialize the game manifest");
    }
    pak_assets.push_back({game_manifest_guid, "GameManifest", *manifest, roots});
    const auto pak = writePak(pak_assets, parsePakGameVersion(settings.game_version));
    if (!pak) {
        return std::unexpected("Cannot build Game.pak, error " + std::to_string(static_cast<unsigned>(pak.error())));
    }
    const std::string_view pak_bytes{reinterpret_cast<const char *>(pak->data()), pak->size()};
    if (const auto written = writeEditorFile(prepared / "Game.pak", pak_bytes); !written) {
        return std::unexpected(written.error().message);
    }

    const auto previous = staging / "previous";
    const bool had_output = std::filesystem::exists(output, error);
    if (error) {
        return std::unexpected("Cannot inspect previous Cook output: " + error.message());
    }
    if (had_output) {
        std::filesystem::rename(output, previous, error);
        if (error) {
            return std::unexpected("Cannot move previous Cook output: " + error.message());
        }
    }
    std::filesystem::rename(prepared, output, error);
    if (!error) {
        return {};
    }
    if (had_output) {
        std::error_code restore_error;
        std::filesystem::rename(previous, output, restore_error);
        if (restore_error) {
            const auto preserved = staging.string();
            cleanup.preserve = true;
            return std::unexpected("Cannot restore previous Cook output. Backup remains at " + preserved);
        }
    }
    return std::unexpected("Cannot publish Cook output: " + error.message());
}

int patchPak(const std::filesystem::path &base, const std::filesystem::path &updated,
             const std::filesystem::path &output) {
    if (std::filesystem::exists(output)) {
        std::cerr << "Patch output already exists\n";
        return 1;
    }
    const auto before = PakArchive::open(base);
    const auto after = PakArchive::open(updated);
    if (!before || !after) {
        std::cerr << "Cannot open the input Pak archives\n";
        return 1;
    }
    const auto patch = after->buildPatchFrom(*before);
    if (!patch) {
        if (patch.error() == PakError::PatchRemovesAssets) {
            std::cerr << "The updated Pak removes assets. Publish a new base archive.\n";
        } else {
            std::cerr << "Cannot build patch, Pak error " << static_cast<unsigned>(patch.error()) << '\n';
        }
        return 1;
    }
    const std::string_view bytes{reinterpret_cast<const char *>(patch->data()), patch->size()};
    if (const auto written = writeEditorFile(output, bytes); !written) {
        std::cerr << written.error().message << '\n';
        return 1;
    }
    return 0;
}

} // namespace

namespace star::tool {

bool runProcess(std::span<const std::string> arguments) {
    std::vector<const char *> argv;
    for (const auto &argument : arguments) {
        argv.push_back(argument.c_str());
    }
    argv.push_back(nullptr);
    auto *process = SDL_CreateProcess(argv.data(), false);
    if (!process) {
        std::cerr << SDL_GetError() << '\n';
        return false;
    }
    int status = -1;
    const bool finished = SDL_WaitProcess(process, true, &status);
    SDL_DestroyProcess(process);
    return finished && status == 0;
}

std::string utf8Path(const std::filesystem::path &path) {
    const auto utf8 = path.u8string();
    return {reinterpret_cast<const char *>(utf8.data()), utf8.size()};
}

std::filesystem::path pathFromUtf8(std::string_view bytes) {
    return std::filesystem::path(std::u8string_view(reinterpret_cast<const char8_t *>(bytes.data()), bytes.size()));
}

} // namespace star::tool

namespace {

using namespace star::tool;

int packageGame(std::span<char *> args) try {
#if defined(_WIN32)
    constexpr auto platform = "windows";
    constexpr auto preset = "win-shipping";
    constexpr auto launcher_name = "star-game.exe";
    constexpr auto script_name = "PackageWindowsGame.cmake";
#elif defined(__APPLE__)
    constexpr auto platform = "macos";
    constexpr auto preset = "mac-shipping";
    constexpr auto launcher_name = "star-game";
    constexpr auto script_name = "PackageUnixGame.cmake";
#else
    constexpr auto platform = "linux";
    constexpr auto preset = "linux-shipping";
    constexpr auto launcher_name = "star-game";
    constexpr auto script_name = "PackageUnixGame.cmake";
#endif
    using namespace std::string_view_literals;
    constexpr std::array passthrough{"runtime-dirs"sv,       "license-files"sv,     "objdump"sv,
                                     "agility-core"sv,       "vc-redist"sv,         "signtool"sv,
                                     "signing-thumbprint"sv, "timestamp-url"sv,     "signing-identity"sv,
                                     "notary-profile"sv,     "bundle-identifier"sv};
    std::map<std::string_view, std::string_view> options;
    if (args.size() % 2 != 0) {
        throw std::runtime_error("Each package option needs a value");
    }
    for (std::size_t index = 0; index < args.size(); index += 2) {
        const std::string_view flag(args[index]);
        const std::string_view value(args[index + 1]);
        if (!flag.starts_with("--") || value.empty() || !options.emplace(flag.substr(2), value).second) {
            throw std::runtime_error("Invalid or duplicate package option");
        }
    }
    std::vector<std::string> extra;
    for (const auto &[option, value] : options) {
        if (option == "project" || option == "platform" || option == "config" || option == "output" ||
            option == "build-dir") {
            continue;
        }
        if (std::ranges::find(passthrough, option) == passthrough.end()) {
            throw std::runtime_error("Unknown package option: " + std::string(option));
        }
        std::string variable(option);
        std::ranges::replace(variable, '-', '_');
        extra.push_back("-D" + variable + "=" + std::string(value));
    }
    if (options["project"].empty() || options["output"].empty() || options["platform"] != platform ||
        options["config"] != "shipping") {
        std::cerr << "Usage: star package --project <file> --platform " << platform
                  << " --config shipping --output <directory> [--build-dir <configured Shipping build>]\n";
        return 2;
    }
    const auto project = EditorProject::open(pathFromUtf8(options["project"]));
    if (!project) {
        throw std::runtime_error(project.error().message);
    }
    const auto build = std::filesystem::absolute(options["build-dir"].empty() ? std::filesystem::path("build") / preset
                                                                              : pathFromUtf8(options["build-dir"]));
    std::ifstream cache(build / "CMakeCache.txt");
    const std::string configuration{std::istreambuf_iterator<char>(cache), {}};
    if (!configuration.contains("STAR_MONOLITHIC:BOOL=ON\n") &&
        !configuration.contains("STAR_MONOLITHIC:BOOL=TRUE\n")) {
        throw std::runtime_error("A configured monolithic Shipping build is required: " + utf8Path(build));
    }
    if (!configuration.contains("CMAKE_BUILD_TYPE:STRING=Shipping\n") &&
        !configuration.contains("CMAKE_CONFIGURATION_TYPES:STRING=")) {
        throw std::runtime_error("The configured build does not provide Shipping");
    }
    constexpr std::string_view cache_source = "CMAKE_HOME_DIRECTORY:INTERNAL=";
    const auto source_index = configuration.find(cache_source);
    if (source_index == std::string::npos) {
        throw std::runtime_error("Cannot locate the source directory of the Shipping build");
    }
    const auto source = source_index + cache_source.size();
    const auto &settings = (*project)->getSettings();
    const bool native = settings.modules.size() == 1 &&
                        settings.modules.front() == "Build/native/star-project-module" STAR_MODULE_SUFFIX;
    const auto native_source = native ? utf8Path((*project)->resolve("source")) : std::string{};
    if (!runProcess(std::array<std::string, 7>{"cmake", "-S",
                                               configuration.substr(source, configuration.find('\n', source) - source),
                                               "-B", utf8Path(build), "-DSTAR_GAME_VERSION=" + settings.game_version,
                                               "-DSTAR_PACKAGE_NATIVE_SOURCE=" + native_source})) {
        throw std::runtime_error("Cannot configure the Shipping game version");
    }
    if (!runProcess(std::array<std::string, 7>{"cmake", "--build", utf8Path(build), "--config", "Shipping", "--target",
                                               "StarGame"})) {
        throw std::runtime_error("Shipping launcher build failed");
    }
    auto launcher = build / "bin" / "Shipping" / launcher_name;
    if (!std::filesystem::exists(launcher)) {
        launcher = build / "bin" / launcher_name;
    }
    std::vector<std::filesystem::path> modules;
    for (const auto &path : settings.modules) {
        modules.push_back((*project)->resolve(path));
    }
    checkPackageModules(launcher, modules, native);
    const auto target = std::ranges::find(platform_names, platform);
    const auto cooked = cookProjectAssets(**project, static_cast<CookPlatform>(target - platform_names.begin()));
    if (!cooked) {
        throw std::runtime_error("Cook failed for " + cooked.error().source.string() + " " + cooked.error().field);
    }
    if (!configuration.contains("STAR_BUILD_SKELETAL_ANIMATION:BOOL=ON\n") &&
        !configuration.contains("STAR_BUILD_SKELETAL_ANIMATION:BOOL=TRUE\n") &&
        std::ranges::any_of(cooked->assets, [](const auto &item) {
            return item.second.type == "SkinnedModel" || item.second.type == "AnimationGraph";
        })) {
        throw std::runtime_error("This project requires STAR_BUILD_SKELETAL_ANIMATION in its Shipping build");
    }
    const auto &display_name = settings.name;
    const auto cooked_dir = (*project)->getRoot() / "Build" / platform / "Cooked";
    if (const auto published = writeCookedProject(*cooked, settings, cooked_dir, platform); !published) {
        throw std::runtime_error(published.error());
    }
    std::string game;
    for (const char ch : display_name) {
        if ((ch >= 'A' && ch <= 'Z') || (ch >= 'a' && ch <= 'z') || (ch >= '0' && ch <= '9')) {
            game += ch;
        } else if (!game.empty() && game.back() != '-') {
            game += '-';
        }
    }
    const auto *base = SDL_GetBasePath();
    if (!base || game.empty()) {
        throw std::runtime_error("Cannot determine the package scripts or output name");
    }
    const auto scripts = pathFromUtf8(base) / "star-package";
    std::vector<std::string> command{"cmake",
                                     "-Dlauncher=" + utf8Path(launcher),
                                     "-Dpak=" + utf8Path(std::filesystem::absolute(cooked_dir / "Game.pak")),
                                     "-Dbuild_report=" +
                                         utf8Path(std::filesystem::absolute(cooked_dir / "asset-registry.yaml")),
                                     "-Dstar_license=" + utf8Path(scripts / "LICENSE"),
                                     "-Dgame_name=" + game,
                                     "-Doutput_dir=" + std::string(options["output"]),
                                     "-Dgame_version=" + settings.game_version};
    if (native) {
        command.emplace_back("-Dverify_game=ON");
    }
    const auto core = launcher.parent_path() / "D3D12" / "D3D12Core.dll";
    if (std::string_view(platform) == "windows" && std::filesystem::is_regular_file(core)) {
        command.push_back("-Dagility_core=" + utf8Path(core));
    }
    command.insert(command.end(), extra.begin(), extra.end());
    command.insert(command.end(), {"-P", utf8Path(scripts / script_name)});
    return runProcess(command) ? 0 : 1;
} catch (const std::exception &error) {
    std::cerr << error.what() << '\n';
    return 1;
}

} // namespace

int main(int argc, char **argv) {
    if (argc >= 2) {
        const std::string_view command(argv[1]);
        if (command == "new" || command == "add" || command == "build") {
            return star::tool::nativeProject(command, std::span(argv + 2, static_cast<std::size_t>(argc - 2)));
        }
    }
    if (argc >= 2 && std::string_view(argv[1]) == "package") {
        return packageGame(std::span(argv + 2, static_cast<std::size_t>(argc - 2)));
    }
    if (argc >= 2 && std::string_view(argv[1]) == "patch") {
        if (argc != 5) {
            std::cerr << "Usage: star patch <base.pak> <updated.pak> <output.pak>\n";
            return 2;
        }
        return patchPak(argv[2], argv[3], argv[4]);
    }
    const auto options = parseOptions(std::span(argv + 1, static_cast<std::size_t>(argc - 1)));
    const auto target = options ? std::ranges::find(platform_names, options->platform) : platform_names.end();
    if (!options || target == platform_names.end() || options->configuration != "shipping") {
        std::cerr
            << "Usage: star cook --project <file.starproject> --platform <windows|linux|macos> --config shipping\n";
        return 2;
    }
    const auto project = EditorProject::open(options->project);
    if (!project) {
        std::cerr << project.error().message << '\n';
        return 1;
    }
    const auto cooked = cookProjectAssets(**project, static_cast<CookPlatform>(target - platform_names.begin()));
    if (!cooked) {
        const auto &error = cooked.error();
        std::cerr << error.source.string() << ' ' << error.type << ' ' << error.field;
        if (error.asset.isValid()) {
            std::cerr << " asset=" << error.asset.toString();
        }
        if (error.object.isValid()) {
            std::cerr << " object=" << error.object.toString();
        }
        if (error.target.isValid()) {
            std::cerr << " target=" << error.target.toString();
        }
        std::cerr << '\n';
        return 1;
    }
    const auto output = (*project)->getRoot() / "Build" / options->platform / "Cooked";
    if (const auto published = writeCookedProject(*cooked, (*project)->getSettings(), output, options->platform); !published) {
        std::cerr << published.error() << '\n';
        return 1;
    }
    std::cout << "Cooked " << cooked->assets.size() << " assets in " << output.string() << '\n';
    return 0;
}
