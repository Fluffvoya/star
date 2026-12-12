#include "asset/game_manifest.hpp"
#include "asset/pak.hpp"
#include "editor/file_io.hpp"
#include "editor/project_cook.hpp"
#include "serialization/archive.hpp"

#include <algorithm>
#include <array>
#include <filesystem>
#include <iostream>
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

std::expected<void, std::string> writeCookedProject(const CookedProject &cooked, std::string_view game,
                                                    const std::filesystem::path &output) {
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
        registry.emplace(id,
                         ArchiveValue{ArchiveValue::Mapping{{"Type", {asset.type}},
                                                            {"File", {filename}},
                                                            {"Size", {PlainScalar{std::to_string(asset.bytes.size())}}},
                                                            {"Dependencies", {std::move(dependencies)}}}});
    }
    ArchiveValue::Sequence unreferenced;
    for (const auto guid : cooked.plan.unreferenced) {
        unreferenced.push_back({guid.toString()});
    }
    const auto yaml =
        serialization::writeYamlValue({ArchiveValue::Mapping{{"Version", {PlainScalar{"1"}}},
                                                             {"Assets", {std::move(registry)}},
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
    const auto manifest = serialization::writeBinary(
        {"star::GameManifest", 1, {{"Name", {std::string(game)}}, {"StartupScene", {roots[0].toString()}}}});
    if (!manifest) {
        return std::unexpected("Cannot serialize the game manifest");
    }
    pak_assets.push_back({game_manifest_guid, "GameManifest", *manifest, roots});
    const auto pak = writePak(pak_assets);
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

int main(int argc, char **argv) {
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
    if (const auto published = writeCookedProject(*cooked, (*project)->getSettings().name, output); !published) {
        std::cerr << published.error() << '\n';
        return 1;
    }
    std::cout << "Cooked " << cooked->assets.size() << " assets in " << output.string() << '\n';
    return 0;
}
