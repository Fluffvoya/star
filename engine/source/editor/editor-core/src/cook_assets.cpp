#include "editor/project_cook.hpp"

#include "animation/animation_graph_asset.hpp"
#include "animation/sprite_animation.hpp"
#include "asset-pipeline/cached_audio_import.hpp"
#include "asset-pipeline/cached_model_import.hpp"
#include "asset-pipeline/cached_sprite_atlas_import.hpp"
#include "asset-pipeline/cached_texture_import.hpp"
#if defined(STAR_COOK_SKELETAL)
#include "animation/skeletal_animation.hpp"
#include "asset-pipeline/skinned_model_importer.hpp"
#endif
#include "asset/material.hpp"
#include "asset/skinned_model.hpp"
#include "asset/sprite_atlas_asset.hpp"
#include "asset/tilemap_asset.hpp"
#include "input/input_actions.hpp"
#if defined(STAR_COOK_UI)
#include "ui/ui_document.hpp"
#include "ui/ui_text.hpp"
#endif
#include "platform/mapped_file.hpp"
#include "scene/components.hpp"
#include "scene/scene_archive.hpp"
#include "scene/world.hpp"
#if defined(STAR_COOK_SLANGC)
#include <SDL3/SDL_process.h>
#endif

#include <algorithm>
#include <array>
#include <new>
#include <utility>

namespace star::editor {
namespace {

using namespace asset_pipeline;
using namespace serialization;

struct ConvertedAsset {
    CookedAsset payload;
    std::vector<CookReference> references;
    std::vector<MaterialVariantKey> shader_variants{};
};

struct CookSceneOwner {
    Scene &scene;
    ~CookSceneOwner() { scene.getWorld().unloadScene(scene); }
};

auto invalidAsset(std::string type, std::string field, Guid object = {}) {
    return std::unexpected(
        CookPlanError{CookPlanErrorCode::InvalidRuntimeData, {}, {}, object, std::move(type), std::move(field), {}});
}

void addReference(std::vector<CookReference> &references, Guid target, std::string type, std::string field,
                  Guid object = {}, std::string expected = {}) {
    if (target.isValid()) {
        references.push_back({target, object, std::move(type), std::move(field), true, std::move(expected)});
    }
}

template <class T, class Visitor>
void scanComponent(const Scene &scene, ObjectHandle handle, std::vector<CookReference> &references, Visitor scan) {
    const auto *component = scene.findComponent<T>(handle);
    if (component == nullptr) {
        return;
    }
    const auto add = [&](Guid target, std::string field, std::string expected = {}) {
        addReference(references, target, std::string(ComponentTraits<T>::name), std::move(field),
                     scene.findObject(handle)->getGuid(), std::move(expected));
    };
    scan(*component, add);
}

void scanSceneReferences(const Scene &scene, std::vector<CookReference> &references) {
    for (const auto handle : scene.getObjects()) {
        scanComponent<MeshRenderer>(scene, handle, references, [](const auto &value, const auto &add) {
            add(value.mesh, "/mesh", "StaticModel");
            for (std::size_t i = 0; i < value.materials.size(); ++i) {
                add(value.materials[i], "/materials/" + std::to_string(i), "Material");
            }
        });
        scanComponent<ConvexCollider3D>(scene, handle, references,
                                        [](const auto &value, const auto &add) { add(value.model, "/model"); });
        scanComponent<MeshCollider3D>(scene, handle, references,
                                      [](const auto &value, const auto &add) { add(value.model, "/model"); });
        scanComponent<AudioSource>(scene, handle, references,
                                   [](const auto &value, const auto &add) { add(value.clip, "/clip", "AudioClip"); });
        scanComponent<SpriteRenderer2D>(scene, handle, references,
                                        [](const auto &value, const auto &add) { add(value.atlas, "/atlas"); });
        scanComponent<TilemapRenderer2D>(scene, handle, references, [](const auto &value, const auto &add) {
            add(value.tilemap, "/tilemap", "Tilemap");
        });
        scanComponent<TilemapCollider2D>(scene, handle, references, [](const auto &value, const auto &add) {
            add(value.tilemap, "/tilemap", "Tilemap");
        });
        scanComponent<SkeletalMeshRenderer>(scene, handle, references, [](const auto &value, const auto &add) {
            add(value.mesh, "/mesh", "SkinnedModel");
        });
        scanComponent<Animator>(scene, handle, references, [](const auto &value, const auto &add) {
            add(value.graph, "/graph", "AnimationGraph");
            add(value.skeleton, "/skeleton", "Skeleton");
        });
    }
}

Guid readGuidField(const ArchiveValue::Mapping &object, std::string_view name) {
    const auto attr = object.find(name);
    if (attr != object.end()) {
        if (const auto *text = std::get_if<std::string>(&attr->second.value)) {
            return Guid::parse(*text).value_or(Guid{});
        }
        if (const auto *scalar = std::get_if<PlainScalar>(&attr->second.value)) {
            return Guid::parse(scalar->text).value_or(Guid{});
        }
    }
    return {};
}

std::expected<void, CookPlanError> scanPrefabLinks(const ArchiveValue &yaml, std::vector<CookReference> &references) {
    const auto &root = std::get<ArchiveValue::Mapping>(yaml.value);
    for (const auto &item : std::get<ArchiveValue::Sequence>(root.at("GameObjects").value)) {
        const auto &object = std::get<ArchiveValue::Mapping>(item.value);
        if (const auto found = object.find("PrefabInstance"); found != object.end()) {
            const auto *instance = std::get_if<ArchiveValue::Mapping>(&found->second.value);
            const auto object_guid = readGuidField(object, "Guid");
            const auto prefab = instance ? readGuidField(*instance, "Prefab") : Guid{};
            if (!prefab.isValid() || !readGuidField(*instance, "RootGuidInPrefab").isValid() ||
                !instance->contains("Overrides") || instance->size() != 3 ||
                !std::holds_alternative<ArchiveValue::Sequence>(instance->at("Overrides").value)) {
                return invalidAsset("Scene", "/GameObjects/PrefabInstance", object_guid);
            }
            addReference(references, prefab, "Scene", "/PrefabInstance/Prefab", object_guid, "Prefab");
        }
    }

    return {};
}

std::expected<ConvertedAsset, CookPlanError> convertScene(World &world, std::string_view source) {
    auto loaded = loadSceneYaml(world, source, LoadPolicy::Strict, {}, SceneSnapshotRestore::Cook);
    if (!loaded) {
        const std::string &path = loaded.error().path;
        Guid object;
        constexpr std::string_view prefix = "/GameObjects/";
        if (path.starts_with(prefix)) {
            const auto separator = path.find('/', prefix.size());
            object =
                Guid::parse(std::string_view(path).substr(prefix.size(), separator - prefix.size())).value_or(Guid{});
        }
        return invalidAsset("Scene", path, object);
    }
    const CookSceneOwner owner{*loaded->scene};

    std::vector<CookReference> references;
    const auto yaml = readYamlValue(source);
    if (!yaml) {
        return invalidAsset("Scene", yaml.error().path);
    }
    if (auto result = scanPrefabLinks(*yaml, references); !result) {
        return std::unexpected(std::move(result.error()));
    }

    auto binary = saveSceneBinary(*loaded->scene);
    if (!binary) {
        return invalidAsset("Scene", binary.error().path);
    }
    ConvertedAsset converted{{"Scene", std::move(*binary)}, std::move(references)};
    scanSceneReferences(*loaded->scene, converted.references);
    return converted;
}

std::expected<ConvertedAsset, CookPlanError> convertMaterial(std::string_view source) {
    auto document = readYaml(source);
    if (!document) {
        return invalidAsset("Material", document.error().path);
    }
    const bool is_instance = document->type_name == "star::MaterialInstance";
    std::optional<Guid> parent;
    MaterialAsset material;
    if (is_instance) {
        auto instance = readMaterialInstance(*document, LoadPolicy::Strict);
        if (!instance) {
            return invalidAsset("MaterialInstance", instance.error().path);
        }
        parent = instance->parent;
        material.parameters = std::move(instance->overrides);
    } else {
        auto base = readMaterial(*document, LoadPolicy::Strict);
        if (!base) {
            return invalidAsset("Material", base.error().path);
        }
        material = std::move(*base);
    }
    for (const auto &parameter : material.parameters) {
        const auto &name = parameter.first;
        if (name != "BaseColor" && name != "Metallic" && name != "Roughness" && name != "BaseColorTexture" &&
            name != "MetallicRoughnessTexture") {
            return invalidAsset("Material", "/Parameters/" + name);
        }
    }
    const auto resolved = resolveMaterial(material);
    if (!resolved) {
        return invalidAsset("Material", resolved.error().path);
    }
    auto binary = writeBinary(*document);
    if (!binary) {
        return invalidAsset("Material", binary.error().path);
    }
    ConvertedAsset converted{{"Material", std::move(*binary)}, {}};
    if (parent) {
        converted.payload.type = "MaterialInstance";
        addReference(converted.references, *parent, "MaterialInstance", "/Parent", {}, "Material");
    } else {
        converted.shader_variants.push_back(material.getVariantKey());
    }
    if (!parent && resolved->shader != builtin_forward_shader) {
        addReference(converted.references, resolved->shader, "Material", "/Shader", {}, "Shader");
    }
    if (resolved->base_color_texture) {
        addReference(converted.references, *resolved->base_color_texture, "Material", "/Parameters/BaseColorTexture",
                     {}, "Texture");
    }
    if (resolved->metallic_roughness_texture) {
        addReference(converted.references, *resolved->metallic_roughness_texture, "Material",
                     "/Parameters/MetallicRoughnessTexture", {}, "Texture");
    }
    return converted;
}

template <class T, class Error>
std::expected<ConvertedAsset, CookPlanError> encodeAsset(std::string type, std::expected<T, Error> payload) {
    if (!payload) {
        return invalidAsset(std::move(type), "/Payload");
    }
    return ConvertedAsset{{std::move(type), std::move(*payload)}, {}};
}

GltfBufferResolver resourceResolver(std::filesystem::path content, std::filesystem::path source) {
    return [content, source](std::string_view name) -> std::expected<std::vector<std::byte>, ModelImportError> {
        std::error_code error;
        const auto root = std::filesystem::canonical(content, error);
        if (error) {
            return std::unexpected(ModelImportError{"Cannot resolve project Content"});
        }
        const auto path = std::filesystem::canonical(content / source.parent_path() / name, error);
        const auto relative = path.lexically_relative(root);
        if (error || relative.empty() || *relative.begin() == "..") {
            return std::unexpected(
                ModelImportError{"Missing glTF resource or path outside Content: " + std::string(name)});
        }
        const auto file = MappedFile::open(path);
        if (!file) {
            return std::unexpected(ModelImportError{"Cannot open glTF resource: " + std::string(name)});
        }
        const auto contents = file->getBytes();
        return std::vector<std::byte>(contents.begin(), contents.end());
    };
}

std::expected<CachedModel, ModelImportError> cookModel(std::span<const std::byte> bytes,
                                                       const std::filesystem::path &content,
                                                       const std::filesystem::path &source, const AssetMeta &meta,
                                                       std::string_view platform, const DerivedDataCache &cache) {
    if (meta.importer != "star::GltfImporter") {
        return importCachedModel(bytes, meta, platform, cache);
    }
    const auto resources = readGltfExternalResources(bytes, resourceResolver(content, source));
    if (!resources) {
        return std::unexpected(resources.error());
    }
    if (resources->empty()) {
        return importCachedModel(bytes, meta, platform, cache);
    }
    std::vector<DerivedDataKey> fingerprints;
    for (const auto &item : *resources) {
        fingerprints.push_back(fingerprintDerivedDataInput(item.second));
    }
    return importCachedModel(
        bytes, meta, platform, cache,
        [&](std::string_view name) -> std::expected<std::vector<std::byte>, ModelImportError> {
            const auto item = resources->find(name);
            if (item == resources->end()) {
                return std::unexpected(ModelImportError{"Untracked glTF resource: " + std::string(name)});
            }
            return item->second;
        },
        fingerprints);
}

std::expected<ConvertedAsset, CookPlanError> convertTiles(const std::filesystem::path &path, std::string_view source) {
    const bool is_map = path.extension() == ".tilemap";
    const std::string type = is_map ? "Tilemap" : "Tileset";
    const auto doc = readYaml(source);
    if (!doc) {
        return invalidAsset(type, doc.error().path);
    }
    const auto entries = is_map ? "Layers" : "Tiles";
    if (doc->fields.size() != 4 || !doc->fields.contains(entries)) {
        return invalidAsset(type, "/Properties");
    }
    const auto *list = std::get_if<ArchiveValue::Sequence>(&doc->fields.at(entries).value);
    if (!list) {
        return invalidAsset(type, entries);
    }
    for (const auto &item : *list) {
        const auto *fields = std::get_if<ArchiveValue::Mapping>(&item.value);
        if (!fields) {
            return invalidAsset(type, entries);
        }
        for (const auto &[key, value] : *fields) {
            if (key != "Name" && (is_map ? key != "Rows" : key != "Rect" && key != "Solid" && key != "Tint")) {
                return invalidAsset(type, "/" + std::string(entries) + "/" + key);
            }
        }
    }
    if (!is_map) {
        const auto palette = readTileset(*doc);
        if (!palette) {
            return invalidAsset(type, palette.error().path);
        }
        auto result = encodeAsset(type, writeBinary(*doc));
        if (result) {
            addReference(result->references, palette->atlas, type, "/Atlas", {}, "Texture");
        }
        return result;
    }
    auto map = readTilemap(*doc);
    if (!map) {
        return invalidAsset(type, map.error().path);
    }
    const auto folder = path.parent_path();
    const auto palette_path =
        folder / std::filesystem::path(
                     std::u8string_view(reinterpret_cast<const char8_t *>(map->tileset.data()), map->tileset.size()));
    auto sidecar = palette_path;
    sidecar += ".meta";
    std::error_code ec;
    const auto parent = std::filesystem::canonical(folder, ec);
    if (ec || std::filesystem::canonical(sidecar, ec).parent_path() != parent || ec ||
        std::filesystem::canonical(palette_path, ec).parent_path() != parent || ec) {
        return invalidAsset(type, "/Tileset");
    }
    const auto file = MappedFile::open(sidecar);
    if (!file) {
        return invalidAsset(type, "/Tileset");
    }
    const auto bytes = file->getBytes();
    const auto meta = readAssetMeta({reinterpret_cast<const char *>(bytes.data()), bytes.size()});
    if (!meta) {
        return invalidAsset(type, "/Tileset");
    }
    map->tileset = meta->guid.toString() + ".tileset";
    const auto cooked = writeTilemap(*map);
    if (!cooked) {
        return invalidAsset(type, cooked.error().path);
    }
    auto result = encodeAsset(type, writeBinary(*cooked));
    if (result) {
        addReference(result->references, meta->guid, type, "/Tileset", {}, "Tileset");
    }
    return result;
}

std::expected<ConvertedAsset, CookPlanError> convertAnimation(std::string_view source, bool sprite) {
    const std::string type = sprite ? "SpriteAnimation" : "AnimationGraph";
    const auto document = readYaml(source);
    if (!document) {
        return invalidAsset(type, document.error().path);
    }
    auto result = encodeAsset(type, writeBinary(*document));
    if (!result) {
        return result;
    }
    if (sprite) {
        const auto clip = readSpriteAnimation(*document);
        if (!clip) {
            return invalidAsset(type, clip.error().path);
        }
        addReference(result->references, clip->atlas, type, "/Atlas", {}, "SpriteAtlas");
        return result;
    }
    const auto graph = readAnimationGraph(*document);
    if (!graph) {
        return invalidAsset(type, graph.error().path);
    }
    for (std::size_t i = 0; i < graph->states.size(); ++i) {
        const auto &state = graph->states[i];
        const auto prefix = "/States/" + std::to_string(i);
        const auto add = [&](Guid guid, std::string field) {
            addReference(result->references, guid, type, prefix + field, {}, "AnimationClip");
        };
        add(state.clip, "/Clip");
        if (state.blend_space) {
            for (auto clip : state.blend_space->clips) {
                add(clip, "/BlendSpace/Clips");
            }
        }
        for (const auto &layer : state.layers) {
            add(layer.clip, "/Layers/Clip");
        }
    }
    return result;
}

#if defined(STAR_COOK_SLANGC)
std::expected<ConvertedAsset, CookPlanError> cookFragment(const std::filesystem::path &content,
                                                          const std::filesystem::path &path,
                                                          std::span<const std::byte> source, const AssetMeta &meta,
                                                          std::string_view platform, const DerivedDataCache &cache) {
    const auto compiler = MappedFile::open(STAR_COOK_SLANGC);
    if (!compiler) {
        return invalidAsset("Shader", "/Compiler");
    }
    const auto temp = content.parent_path() / "Intermediate" / "Shaders";
    std::error_code error;
    std::filesystem::create_directories(temp, error);
    if (error) {
        return invalidAsset("Shader", "/Intermediate");
    }
    const auto utf8 = [](const std::filesystem::path &value) {
        const auto text = value.u8string();
        return std::string(reinterpret_cast<const char *>(text.data()), text.size());
    };
    const auto input = utf8(path);
    const auto fingerprint = fingerprintDerivedDataInput(compiler->getBytes());
    const std::string_view text(reinterpret_cast<const char *>(source.data()), source.size());
    // Bypass the cache for source with preprocessor or module dependencies.
    const bool standalone = !text.contains('#') && !text.contains("import") && !text.contains("__include");
    const auto compile = [&](const char *target,
                             const char *profile) -> std::expected<std::vector<std::byte>, CookPlanError> {
        const auto key = makeDerivedDataKey(source, meta, std::string(platform) + "-fragmentMain-" + target + "-1",
                                            std::span(&fingerprint, 1));
        if (!key) {
            return invalidAsset("Shader", "/Settings");
        }
        if (standalone) {
            if (auto cached = cache.read(*key); cached && *cached && !(**cached).empty()) {
                return std::move(**cached);
            }
        }
        const auto file = temp / (Guid::generate().toString() + "." + target);
        struct Cleanup {
            std::filesystem::path file;
            ~Cleanup() {
                std::error_code ignored;
                std::filesystem::remove(file, ignored);
            }
        } cleanup{file};
        const auto output = utf8(file);
        const char *args[] = {STAR_COOK_SLANGC,
                              input.c_str(),
                              "-entry",
                              "fragmentMain",
                              "-stage",
                              "fragment",
                              "-target",
                              target,
                              "-o",
                              output.c_str(),
                              profile ? "-profile" : nullptr,
                              profile,
                              nullptr};
        auto *process = SDL_CreateProcess(args, false);
        if (!process) {
            return invalidAsset("Shader", "/Compiler");
        }
        int status = -1;
        const bool completed = SDL_WaitProcess(process, true, &status);
        SDL_DestroyProcess(process);
        if (!completed || status != 0) {
            return invalidAsset("Shader", std::string("/fragmentMain/") + target);
        }
        const auto mapped = MappedFile::open(file);
        if (!mapped || mapped->getBytes().empty() || mapped->getBytes().size() > UINT32_MAX) {
            return invalidAsset("Shader", "/Bytecode");
        }
        const auto bytes = mapped->getBytes();
        if (standalone) {
            static_cast<void>(cache.store(*key, bytes));
        }
        return std::vector<std::byte>(bytes.begin(), bytes.end());
    };
    std::vector<std::byte> data{std::byte{'S'}, std::byte{'F'}, std::byte{'S'}, std::byte{'1'}, {}, {}, {}, {}};
    if (!platform.starts_with("macos")) {
        auto spirv = compile("spirv", "spirv_1_6");
        if (!spirv) {
            return std::unexpected(spirv.error());
        }
        for (unsigned i = 0; i < 4; ++i) {
            data[4 + i] = static_cast<std::byte>((spirv->size() >> (8 * i)) & 255U);
        }
        data.insert(data.end(), spirv->begin(), spirv->end());
    }
    const bool metal = platform.starts_with("macos");
    bool native = metal;
#if defined(STAR_COOK_DXIL)
    native = native || platform.starts_with("windows");
#endif
    if (native) {
        auto code = metal ? compile("metal", nullptr) : compile("dxil", "sm_6_6");
        if (!code) {
            return std::unexpected(code.error());
        }
        data.insert(data.end(), code->begin(), code->end());
    }
    return ConvertedAsset{{"Shader", std::move(data)}, {}};
}
#endif
struct SkinCache {
#if defined(STAR_COOK_SKELETAL)
    std::map<Guid, ImportedSkinnedModel> imports;
#endif
};

#if defined(STAR_COOK_SKELETAL)
std::expected<ConvertedAsset, CookPlanError> convertSkin(SkinCache &cache, const std::filesystem::path &content,
                                                         const AssetLocation &location, const AssetMeta &meta,
                                                         std::span<const std::byte> bytes) {
    const auto &sub = meta.sub_assets.at(*location.sub_asset_index);
    auto found = cache.imports.find(meta.guid);
    if (found == cache.imports.end()) {
        auto imported = meta.importer == "star::FbxImporter"
                            ? importFbxSkinnedModel(bytes)
                            : importGltfSkinnedModel(bytes, resourceResolver(content, location.source));
        if (!imported) {
            return invalidAsset(sub.type, imported.error().message);
        }
        found = cache.imports.emplace(meta.guid, std::move(*imported)).first;
    }
    const auto &model = found->second;
    if (sub.type == "Skeleton") {
        return ConvertedAsset{{sub.type, model.animation.skeleton}, {}};
    }
    if (sub.type == "AnimationClip") {
        const auto clip = std::ranges::find(model.clip_names, sub.name);
        if (clip == model.clip_names.end() || std::ranges::count(model.clip_names, sub.name) != 1) {
            return invalidAsset(sub.type, "/SubAssets/" + sub.name);
        }
        return ConvertedAsset{
            {sub.type, model.animation.clips.at(static_cast<std::size_t>(clip - model.clip_names.begin()))}, {}};
    }
    return encodeAsset(sub.type, writeSkinnedModel(model.model));
}
#endif
std::expected<ConvertedAsset, CookPlanError> convertAsset(World &world, [[maybe_unused]] SkinCache &skin_cache,
                                                          const std::filesystem::path &content,
                                                          const AssetLocation &location, const AssetMeta &meta,
                                                          std::string_view platform, const DerivedDataCache &cache) {
    const auto mapped = MappedFile::open(content / location.source);
    if (!mapped) {
        return invalidAsset(meta.importer, "/Source");
    }
    const auto bytes = mapped->getBytes();
    const std::string_view source{reinterpret_cast<const char *>(bytes.data()), bytes.size()};
    const auto extension = location.source.extension();
    if (!location.sub_asset_index && extension == ".input") {
        const auto document = readYaml(source);
        if (!document) {
            return invalidAsset("InputActions", document.error().path);
        }
        const auto actions = input::InputActions::readArchive(*document);
        if (!actions) {
            return invalidAsset("InputActions", actions.error().path);
        }
        return encodeAsset("InputActions", writeBinary(*document));
    }
#if defined(STAR_COOK_UI)
    if (!location.sub_asset_index && (extension == ".ui" || extension == ".strings")) {
        const bool layout = extension == ".ui";
        const auto type = layout ? "UIDocument" : "StringTable";
        const auto document = readYaml(source);
        if (!document || (layout ? !ui::readDocument(*document) : !ui::readStringTable(*document))) {
            return invalidAsset(type, "/Properties");
        }
        return encodeAsset(type, writeBinary(*document));
    }
    if (!location.sub_asset_index && extension == ".uss") {
        const auto style = ui::cookStyleSheet(source);
        if (!style) {
            return invalidAsset("UIStyle", "/Rules");
        }
        return encodeAsset("UIStyle", writeBinary(*style));
    }
    if (!location.sub_asset_index && (extension == ".ttf" || extension == ".otf")) {
        const auto key = makeDerivedDataKey(bytes, meta, std::string(platform) + "-msdf-1");
        if (!key) {
            return invalidAsset("Font", "/Settings");
        }
        if (auto hit = cache.read(*key); hit && *hit && ui::FontAtlas::loadCooked(**hit)) {
            return ConvertedAsset{{"Font", std::move(**hit)}, {}};
        }
        auto font = encodeAsset("Font", ui::FontAtlas::cookFont(bytes));
        if (font) {
            static_cast<void>(cache.store(*key, font->payload.bytes));
        }
        return font;
    }
#endif
#if defined(STAR_COOK_SLANGC)
    if (!location.sub_asset_index && extension == ".slang") {
        return cookFragment(content, content / location.source, bytes, meta, platform, cache);
    }
#endif
    if (!location.sub_asset_index && (extension == ".animgraph" || extension == ".spriteanim")) {
        return convertAnimation(source, extension == ".spriteanim");
    }
#if defined(STAR_COOK_SKELETAL)
    if (!location.sub_asset_index && (extension == ".ssm" || extension == ".ssk" || extension == ".san")) {
        const std::string type = extension == ".ssm"   ? "SkinnedModel"
                                 : extension == ".ssk" ? "Skeleton"
                                                       : "AnimationClip";
        if ((extension == ".ssm" && !readSkinnedModel(bytes)) || (extension == ".ssk" && !Skeleton::load(bytes)) ||
            (extension == ".san" && !AnimationClip::load(bytes))) {
            return invalidAsset(type, "/Payload");
        }
        return ConvertedAsset{{type, {bytes.begin(), bytes.end()}}, {}};
    }
    if (location.sub_asset_index && (meta.importer == "star::GltfImporter" || meta.importer == "star::FbxImporter")) {
        const auto &type = meta.sub_assets.at(*location.sub_asset_index).type;
        if (type == "SkinnedModel" || type == "AnimationClip" || type == "Skeleton") {
            return convertSkin(skin_cache, content, location, meta, bytes);
        }
    }
#endif
    if (meta.importer == "star::GltfImporter" || meta.importer == "star::FbxImporter" ||
        meta.importer == "star::ObjImporter") {
        auto imported = cookModel(bytes, content, location.source, meta, platform, cache);
        if (!imported) {
            return invalidAsset("StaticModel", imported.error().message);
        }
        if (location.sub_asset_index) {
            const auto &sub_asset = meta.sub_assets[*location.sub_asset_index];
            auto &parts = imported->model.parts;
            const auto part = std::ranges::find(parts, sub_asset.name, &StaticMeshPart::name);
            if (part == parts.end()) {
                return invalidAsset("StaticModel", "/SubAssets/" + sub_asset.name);
            }
            auto selected = std::move(*part);
            parts.clear();
            parts.push_back(std::move(selected));
        }
        auto converted = encodeAsset("StaticModel", writeModelAsset(imported->model));
        if (converted) {
            for (const auto &part : imported->model.parts) {
                MaterialRenderState state{.double_sided = true};
                if (part.material) {
                    state = {part.material->blend, part.material->shading, part.material->double_sided, true};
                }
                converted->shader_variants.push_back({builtin_forward_shader, state});
            }
        }
        return converted;
    }
    if (location.sub_asset_index) {
        return invalidAsset(meta.importer, "/SubAssets");
    }
    if (location.source.extension() == ".scene") {
        return convertScene(world, source);
    }
    if (location.source.extension() == ".prefab") {
        const auto scene = world.createScene();
        if (!scene) {
            return invalidAsset("Prefab", "/GameObjects");
        }
        const CookSceneOwner owner{**scene};
        const auto instance =
            instantiatePrefabYaml(**scene, source, meta.guid, {}, LoadPolicy::Strict, true, SceneSnapshotRestore::Cook);
        if (!instance) {
            return invalidAsset("Prefab", instance.error().path);
        }
        const auto yaml = readYamlValue(source);
        if (!yaml) {
            return invalidAsset("Prefab", yaml.error().path);
        }
        auto converted =
            encodeAsset("Prefab", writeBinary({"Prefab", 1, std::get<ArchiveValue::Mapping>(yaml->value)}));
        if (converted) {
            if (auto result = scanPrefabLinks(*yaml, converted->references); !result) {
                return std::unexpected(std::move(result.error()));
            }
            scanSceneReferences(**scene, converted->references);
        }
        return converted;
    }
    if (location.source.extension() == ".mat") {
        return convertMaterial(source);
    }
    if (location.source.extension() == ".tilemap" || location.source.extension() == ".tileset") {
        return convertTiles(content / location.source, source);
    }
    if (meta.importer == "star::TextureImporter") {
        auto imported = importCachedTexture(bytes, meta, platform, cache);
        if (!imported) {
            return invalidAsset("Texture", imported.error().detail);
        }
        return encodeAsset("Texture", writeTextureAsset(imported->texture));
    }
    if (meta.importer == audio_importer_name) {
        auto imported = importCachedAudioClip(bytes, meta, platform, cache);
        if (!imported) {
            return invalidAsset("AudioClip", imported.error().detail);
        }
        return encodeAsset("AudioClip", writeAudioClipAsset(imported->clip));
    }
    if (meta.importer == sprite_atlas_importer_name) {
        auto imported = importCachedSpriteAtlas(bytes, meta, platform, cache);
        if (!imported) {
            return invalidAsset("SpriteAtlas", imported.error().detail);
        }
        auto document = writeSpriteAtlas(imported->atlas);
        if (!document) {
            return invalidAsset("SpriteAtlas", document.error().path);
        }
        auto converted = encodeAsset("SpriteAtlas", writeBinary(*document));
        if (converted) {
            for (const auto &page : imported->atlas.pages) {
                addReference(converted->references, page.texture, "SpriteAtlas", "/Pages/" + page.name + "/Texture");
            }
        }
        return converted;
    }
    return invalidAsset(meta.importer, "/Importer");
}

} // namespace

std::expected<CookedAsset, asset_pipeline::CookPlanError> reimportAsset(const EditorProject &project, World &world,
                                                                        Guid asset) {
    const auto content = project.getRoot() / "Content";
    AssetDatabase database;
    if (world.isPlaying() || !database.scan(content)) {
        return invalidAsset("Project", "/Content");
    }
    const auto *location = database.findAsset(asset);
    if (!location) {
        return invalidAsset("Asset", "/Guid");
    }
#if defined(_WIN32)
    constexpr auto scope = "windows-cook-1";
#elif defined(__APPLE__)
    constexpr auto scope = "macos-cook-1";
#else
    constexpr auto scope = "linux-cook-1";
#endif
    SkinCache skins;
    const DerivedDataCache cache(project.getRoot() / "Intermediate" / "DDC" / scope, true);
    auto converted = convertAsset(world, skins, content, *location, *database.findMeta(location->source), scope, cache);
    if (!converted) {
        return std::unexpected(std::move(converted.error()));
    }
    return std::move(converted->payload);
}

std::expected<CookedProject, asset_pipeline::CookPlanError> cookProjectAssets(const EditorProject &project,
                                                                              CookPlatform platform) try {
    constexpr std::array platforms{"windows", "linux", "macos"};
    const auto index = static_cast<std::size_t>(platform);
    if (index >= platforms.size()) {
        return invalidAsset("ProjectSettings", "/Platform");
    }
    const auto content = project.getRoot() / "Content";
    const std::string cache_scope = std::string(platforms[index]) + "-cook-1";
    const DerivedDataCache cache(project.getRoot() / "Intermediate" / "DDC" / cache_scope);
    World world;
    for (const auto &module : project.getSettings().modules) {
        if (const auto loaded = world.loadGameModule(project.resolve(module)); !loaded) {
            return std::unexpected(CookPlanError{CookPlanErrorCode::InvalidRuntimeData,
                                                 project.getPath(),
                                                 {},
                                                 {},
                                                 "GameModule",
                                                 "/Modules/" + module.generic_string() + " (error " +
                                                     std::to_string(static_cast<unsigned>(loaded.error())) + ")",
                                                 {}});
        }
    }
    CookedProject cooked;
    SkinCache skin_cache;
    std::map<Guid, std::vector<CookReference>> checked_references;
    auto plan = planProjectCook(
        project,
        [&](Guid guid, const AssetLocation &location,
            const AssetMeta &meta) -> std::expected<std::vector<CookReference>, CookPlanError> {
            auto converted = convertAsset(world, skin_cache, content, location, meta, cache_scope, cache);
            if (!converted) {
                return std::unexpected(std::move(converted.error()));
            }
            if (converted->payload.type == "SkinnedModel") {
                const auto model = readSkinnedModel(converted->payload.bytes);
                if (!model) {
                    return invalidAsset("SkinnedModel", "/Payload");
                }
                for (const auto &part : model->geometry.parts) {
                    MaterialRenderState state{.double_sided = true};
                    if (part.material) {
                        state = {part.material->blend, part.material->shading, part.material->double_sided, true};
                    }
                    converted->shader_variants.push_back({builtin_forward_shader, state});
                }
            }
            cooked.assets.emplace(guid, std::move(converted->payload));
            for (const auto &ref : converted->references) {
                if (!ref.expected_type.empty()) {
                    checked_references[guid].push_back(ref);
                }
            }
            cooked.shader_variants.insert(cooked.shader_variants.end(), converted->shader_variants.begin(),
                                          converted->shader_variants.end());
            return std::move(converted->references);
        });
    if (!plan) {
        return std::unexpected(std::move(plan.error()));
    }
    // Only prefab containment must be acyclic. Ordinary asset references may form cycles.
    std::map<Guid, std::size_t> incoming;
    for (const auto &[id, asset] : cooked.assets) {
        if (asset.type == "Prefab") {
            incoming.emplace(id, 0);
        }
    }
    for (const auto &[id, refs] : checked_references) {
        if (incoming.contains(id)) {
            for (const auto &ref : refs) {
                if (ref.expected_type == "Prefab" && incoming.contains(ref.target)) {
                    ++incoming.at(ref.target);
                }
            }
        }
    }
    std::vector<Guid> ready;
    for (const auto &[id, count] : incoming) {
        if (count == 0) {
            ready.push_back(id);
        }
    }
    while (!ready.empty()) {
        const auto id = ready.back();
        ready.pop_back();
        incoming.erase(id);
        for (const auto &ref : checked_references[id]) {
            if (ref.expected_type == "Prefab" && incoming.contains(ref.target) && --incoming.at(ref.target) == 0) {
                ready.push_back(ref.target);
            }
        }
    }
    if (!incoming.empty()) {
        const auto id = incoming.begin()->first;
        return std::unexpected(CookPlanError{CookPlanErrorCode::InvalidRuntimeData,
                                             content / plan->reachable.at(id).location.source,
                                             id,
                                             {},
                                             "Prefab",
                                             "/PrefabInstance/Cycle",
                                             {}});
    }
    // Resolve against original parents before type checking scene material slots.
    std::map<Guid, std::vector<std::byte>> flattened;
    for (const auto &[id, payload] : cooked.assets) {
        if (payload.type != "MaterialInstance") {
            continue;
        }
        const auto doc = readBinary(payload.bytes);
        const auto instance =
            doc.and_then([](const auto &value) { return readMaterialInstance(value, LoadPolicy::Strict); });
        if (!instance) {
            return invalidAsset(payload.type, instance.error().path);
        }
        const auto parent = cooked.assets.find(instance->parent);
        if (parent == cooked.assets.end() || parent->second.type != "Material") {
            return std::unexpected(CookPlanError{CookPlanErrorCode::InvalidRuntimeData,
                                                 content / plan->reachable.at(id).location.source,
                                                 id,
                                                 {},
                                                 payload.type,
                                                 "/Parent",
                                                 instance->parent});
        }
        const auto material =
            readBinary(parent->second.bytes)
                .and_then([](const auto &value) { return readMaterial(value, LoadPolicy::Strict); })
                .and_then([&](const auto &base) { return resolveMaterialInstance(instance->parent, base, *instance); });
        if (!material || !resolveMaterial(*material)) {
            return invalidAsset(payload.type, "/Overrides");
        }
        auto binary = writeMaterial(*material).and_then(writeBinary);
        if (!binary) {
            return invalidAsset(payload.type, binary.error().path);
        }
        flattened.emplace(id, std::move(*binary));
    }
    for (auto &[id, bytes] : flattened) {
        cooked.assets.at(id) = {"Material", std::move(bytes)};
    }
    for (const auto &[source, references] : checked_references) {
        for (const auto &ref : references) {
            const auto target = cooked.assets.find(ref.target);
            if (ref.type == "SpriteAnimation" && target != cooked.assets.end() &&
                target->second.type == "SpriteAtlas") {
                const auto clip = readBinary(cooked.assets.at(source).bytes).and_then(readSpriteAnimation);
                const auto atlas = readBinary(target->second.bytes).and_then(readSpriteAtlas);
                if (!clip || !atlas || std::ranges::any_of(clip->frames, [&](const auto &frame) {
                        return !findSpriteRegion(*atlas, frame.region);
                    })) {
                    return std::unexpected(CookPlanError{CookPlanErrorCode::InvalidRuntimeData,
                                                         content / plan->reachable.at(source).location.source,
                                                         source,
                                                         {},
                                                         "SpriteAnimation",
                                                         "/Frames/Region",
                                                         ref.target});
                }
            }
            if (ref.type == "Tilemap" && target != cooked.assets.end() && target->second.type == "Tileset") {
                const auto map = readBinary(cooked.assets.at(source).bytes).and_then(readTilemap);
                const auto palette = readBinary(target->second.bytes).and_then(readTileset);
                if (!map || !palette || !tilesFitPalette(*map, *palette)) {
                    return std::unexpected(CookPlanError{CookPlanErrorCode::InvalidRuntimeData,
                                                         content / plan->reachable.at(source).location.source,
                                                         source,
                                                         {},
                                                         "Tilemap",
                                                         "/Layers/Rows",
                                                         ref.target});
                }
            }
            if (target != cooked.assets.end() && target->second.type != ref.expected_type) {
                return std::unexpected(CookPlanError{
                    CookPlanErrorCode::InvalidRuntimeData, content / plan->reachable.at(source).location.source, source,
                    ref.object, ref.type,
                    ref.field + " (expected " + ref.expected_type + ", found " + target->second.type + ")",
                    ref.target});
            }
        }
    }
    cooked.plan = std::move(*plan);
    return cooked;
} catch (const std::bad_alloc &) {
    return std::unexpected(CookPlanError{CookPlanErrorCode::AllocationFailed, {}, {}, {}, {}, {}, {}});
}

} // namespace star::editor
