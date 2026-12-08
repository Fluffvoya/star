#include "asset-pipeline/model_importer.hpp"
#include "asset/skinned_model.hpp"

#ifdef STAR_WITH_SKELETAL_IMPORT
#include "skin_import_internal.hpp"
#endif

#include <ufbx.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <memory>
#include <utility>

namespace star::asset_pipeline {
namespace {

math::Vector3 toVector(ufbx_vec3 value) {
    return {static_cast<float>(value.x), static_cast<float>(value.y), static_cast<float>(value.z)};
}

std::string copyString(ufbx_string text) {
    return text.length == 0 ? std::string{} : std::string(text.data, text.length);
}

bool isFinite(const StaticMeshVertex &vertex) {
    return std::isfinite(vertex.position.x) && std::isfinite(vertex.position.y) && std::isfinite(vertex.position.z) &&
           std::isfinite(vertex.normal.x) && std::isfinite(vertex.normal.y) && std::isfinite(vertex.normal.z) &&
           std::isfinite(vertex.uv.x) && std::isfinite(vertex.uv.y);
}

std::expected<StaticMeshPart, ModelImportError> importPart(const ufbx_node &node, const ufbx_mesh_part &part,
                                                           std::span<std::uint32_t> triangles,
                                                           std::span<const SkinWeights> vertex_weights = {},
                                                           std::vector<SkinWeights> *output_weights = nullptr) {
    const auto &mesh = *node.mesh;
    const auto &transform = output_weights ? ufbx_identity_matrix : node.geometry_to_world;
    const auto normal_matrix = ufbx_matrix_for_normals(&transform);
    const bool mirrored = ufbx_matrix_determinant(&transform) < 0;
    StaticMeshPart output;
    output.name = copyString(node.name);
    if (part.index < node.materials.count) {
        output.material_name = copyString(node.materials.data[part.index]->name);
    }
    if (part.num_triangles > std::numeric_limits<std::uint32_t>::max() / 3 ||
        part.num_triangles > output.vertices.max_size() / 3) {
        return std::unexpected(ModelImportError{"Mesh part exceeds index capacity"});
    }
    output.vertices.reserve(part.num_triangles * 3);
    if (output_weights) {
        output_weights->reserve(part.num_triangles * 3);
    }
    for (const auto face_index : part.face_indices) {
        const auto face = mesh.faces.data[face_index];
        if (face.num_indices < 3) {
            continue;
        }
        const auto count = ufbx_triangulate_face(triangles.data(), triangles.size(), &mesh, face);
        if (count == 0) {
            return std::unexpected(ModelImportError{"Cannot triangulate mesh face"});
        }
        for (std::size_t triangle = 0; triangle < count; ++triangle) {
            auto corners = triangles.subspan(triangle * 3, 3);
            if (mirrored) {
                std::swap(corners[1], corners[2]);
            }
            for (const auto corner : corners) {
                const auto position = ufbx_get_vertex_vec3(&mesh.vertex_position, corner);
                const auto normal = ufbx_get_vertex_vec3(&mesh.vertex_normal, corner);
                const auto world_normal = ufbx_transform_direction(&normal_matrix, normal);
                StaticMeshVertex vertex;
                vertex.position = toVector(ufbx_transform_position(&transform, position));
                vertex.normal = toVector(ufbx_vec3_normalize(world_normal));
                if (mirrored) {
                    vertex.normal = -vertex.normal;
                }
                if (mesh.vertex_uv.exists) {
                    const auto uv = ufbx_get_vertex_vec2(&mesh.vertex_uv, corner);
                    vertex.uv = {static_cast<float>(uv.x), 1.0F - static_cast<float>(uv.y)};
                }
                if (!isFinite(vertex)) {
                    return std::unexpected(ModelImportError{"Mesh contains a non-finite attribute"});
                }
                output.vertices.push_back(vertex);
                if (output_weights) {
                    output_weights->push_back(vertex_weights[mesh.vertex_indices.data[corner]]);
                }
            }
        }
    }

    static_assert(sizeof(StaticMeshVertex) == 8 * sizeof(float));
    output.indices.resize(output.vertices.size());
    std::array<ufbx_vertex_stream, 2> streams{
        {{output.vertices.data(), output.vertices.size(), sizeof(StaticMeshVertex)}, {}}};
    if (output_weights) {
        streams[1] = {output_weights->data(), output_weights->size(), sizeof(SkinWeights)};
    }
    const auto unique = ufbx_generate_indices(streams.data(), output_weights ? 2 : 1, output.indices.data(),
                                              output.indices.size(), nullptr, nullptr);
    if (unique == 0) {
        return std::unexpected(ModelImportError{"Cannot index mesh vertices"});
    }
    output.vertices.resize(unique);
    if (output_weights) {
        output_weights->resize(unique);
    }
    return output;
}

} // namespace

std::expected<ImportedStaticModel, ModelImportError> importStaticModel(std::span<const std::byte> source,
                                                                       StaticModelFormat format) {
    if (source.empty()) {
        return std::unexpected(ModelImportError{"Empty model source"});
    }
    ufbx_load_opts options{};
    options.file_format = format == StaticModelFormat::Fbx ? UFBX_FILE_FORMAT_FBX : UFBX_FILE_FORMAT_OBJ;
    options.target_axes = ufbx_axes_right_handed_y_up;
    options.target_unit_meters = 1.0;
    options.generate_missing_normals = true;

    ufbx_error error{};
    using Scene = std::unique_ptr<ufbx_scene, decltype(&ufbx_free_scene)>;
    Scene scene(ufbx_load_memory(source.data(), source.size(), &options, &error), ufbx_free_scene);
    if (!scene) {
        std::array<char, 1024> message{};
        ufbx_format_error(message.data(), message.size(), &error);
        return std::unexpected(ModelImportError{message.data()});
    }

    ImportedStaticModel model;
    for (const auto *node : scene->nodes) {
        const auto *mesh = node->mesh;
        if (!mesh || mesh->num_triangles == 0) {
            continue;
        }
        if (mesh->skin_deformers.count != 0 || mesh->blend_deformers.count != 0 || mesh->cache_deformers.count != 0) {
            return std::unexpected(ModelImportError{"Mesh deformers require a non-static importer"});
        }
        if (!mesh->vertex_position.exists || !mesh->vertex_normal.exists) {
            return std::unexpected(ModelImportError{"Mesh is missing positions or normals"});
        }
        if (mesh->max_face_triangles > std::vector<std::uint32_t>().max_size() / 3) {
            return std::unexpected(ModelImportError{"Face exceeds triangulation capacity"});
        }
        std::vector<std::uint32_t> triangles(mesh->max_face_triangles * 3);
        for (const auto &part : mesh->material_parts) {
            if (part.num_triangles == 0) {
                continue;
            }
            auto imported = importPart(*node, part, triangles);
            if (!imported) {
                return std::unexpected(std::move(imported.error()));
            }
            model.parts.push_back(std::move(*imported));
        }
    }
    if (model.parts.empty()) {
        return std::unexpected(ModelImportError{"Model contains no triangle geometry"});
    }
    return model;
}

#ifdef STAR_WITH_SKELETAL_IMPORT
namespace {

std::unexpected<ModelImportError> skinFailure(std::string message) {
    return std::unexpected(ModelImportError{std::move(message)});
}

math::Quat toQuaternion(ufbx_quat value) {
    return {static_cast<float>(value.x), static_cast<float>(value.y), static_cast<float>(value.z),
            static_cast<float>(value.w)};
}

math::Mat4 toMatrix(ufbx_matrix value) {
    math::Mat4 result;
    for (std::size_t index = 0; index < 4; ++index) {
        const auto &column = value.cols[index];
        result.columns[index] = {static_cast<float>(column.x), static_cast<float>(column.y),
                                 static_cast<float>(column.z), index == 3 ? 1.0F : 0.0F};
    }
    return result;
}

struct FbxRig {
    std::vector<SourceJoint> joints;
    std::vector<std::int16_t> indices;
};

std::expected<FbxRig, ModelImportError> readFbxRig(const ufbx_scene &scene, const ufbx_skin_deformer &skin) {
    FbxRig rig{{}, std::vector<std::int16_t>(scene.nodes.count, -1)};
    for (const auto *cluster : skin.clusters) {
        if (!cluster->bone_node) {
            return skinFailure("FBX skin cluster has no bone");
        }
        std::vector<const ufbx_node *> chain;
        for (const auto *node = cluster->bone_node; node && rig.indices[node->typed_id] < 0; node = node->parent) {
            if (chain.size() + rig.joints.size() >= 1024) {
                return skinFailure("FBX skeleton exceeds joint capacity");
            }
            chain.push_back(node);
        }
        while (!chain.empty()) {
            const auto *node = chain.back();
            chain.pop_back();
            const auto &transform = node->local_transform;
            const auto parent = node->parent ? rig.indices[node->parent->typed_id] : static_cast<std::int16_t>(-1);
            rig.indices[node->typed_id] = static_cast<std::int16_t>(rig.joints.size());
            rig.joints.push_back(
                {"node-" + std::to_string(node->typed_id),
                 parent,
                 {toVector(transform.translation), toQuaternion(transform.rotation), toVector(transform.scale)}});
        }
    }
    return rig;
}

template <typename Keys, typename Output, typename Convert>
void readFbxChannel(Keys keys, Output &output, Convert convert, double start, float duration) {
    output.reserve(keys.count);
    for (const auto &key : keys) {
        const auto time = std::clamp(static_cast<float>(key.time - start), 0.0F, duration);
        const auto value = convert(key.value);
        if (!output.empty() && output.back().time == time) {
            output.back().value = value;
        } else {
            output.push_back({time, value});
        }
    }
}

std::expected<std::vector<SourceAnimation>, ModelImportError> readFbxClips(const ufbx_scene &scene, const FbxRig &rig) {
    std::vector<SourceAnimation> result;
    for (const auto *stack : scene.anim_stacks) {
        ufbx_bake_opts options{};
        options.resample_rate = 30.0;
        ufbx_error error{};
        const std::unique_ptr<ufbx_baked_anim, decltype(&ufbx_free_baked_anim)> baked(
            ufbx_bake_anim(&scene, stack->anim, &options, &error), ufbx_free_baked_anim);
        if (!baked || !std::isfinite(baked->playback_duration) || baked->playback_duration < 0.0) {
            return skinFailure("Cannot bake FBX animation stack");
        }
        const float duration = std::max(static_cast<float>(baked->playback_duration), 1.0F / 60.0F);
        SourceAnimation clip{copyString(stack->name), duration, std::vector<SourceJointTrack>(rig.joints.size())};
        bool animated = false;
        for (const auto &node : baked->nodes) {
            const auto index = rig.indices[node.typed_id];
            if (index < 0) {
                continue;
            }
            animated = true;
            auto &track = clip.tracks[static_cast<std::size_t>(index)];
            readFbxChannel(node.translation_keys, track.translations, toVector, baked->playback_time_begin, duration);
            readFbxChannel(node.rotation_keys, track.rotations, toQuaternion, baked->playback_time_begin, duration);
            readFbxChannel(node.scale_keys, track.scales, toVector, baked->playback_time_begin, duration);
        }
        if (animated) {
            if (clip.name.empty()) {
                clip.name = "clip-" + std::to_string(result.size());
            }
            result.push_back(std::move(clip));
        }
    }
    return result;
}

std::expected<std::vector<SkinWeights>, ModelImportError> readFbxWeights(const ufbx_skin_deformer &skin) {
    std::vector<SkinWeights> result;
    result.reserve(skin.vertices.count);
    std::vector<SourceInfluence> weights;
    for (const auto &vertex : skin.vertices) {
        weights.clear();
        for (std::uint32_t index = 0; index < vertex.num_weights; ++index) {
            const auto &source = skin.weights.data[vertex.weight_begin + index];
            weights.emplace_back(static_cast<std::uint8_t>(source.cluster_index), source.weight);
        }
        const auto packed = packSkinWeights(weights);
        if (!packed) {
            return skinFailure("FBX skin vertex has no influence");
        }
        result.push_back(*packed);
    }
    return result;
}

} // namespace

std::expected<ImportedSkinnedModel, ModelImportError> importFbxSkinnedModel(std::span<const std::byte> source,
                                                                            std::size_t skinned_mesh) {
    try {
        ufbx_load_opts options{};
        options.file_format = UFBX_FILE_FORMAT_FBX;
        options.target_axes = ufbx_axes_right_handed_y_up;
        options.target_unit_meters = 1.0;
        options.generate_missing_normals = true;
        options.inherit_mode_handling = UFBX_INHERIT_MODE_HANDLING_HELPER_NODES;
        ufbx_error error{};
        const std::unique_ptr<ufbx_scene, decltype(&ufbx_free_scene)> scene(
            ufbx_load_memory(source.data(), source.size(), &options, &error), ufbx_free_scene);
        if (!scene) {
            std::array<char, 1024> message{};
            ufbx_format_error(message.data(), message.size(), &error);
            return skinFailure(message.data());
        }
        const ufbx_node *selected = nullptr;
        for (const auto *node : scene->nodes) {
            if (node->mesh && node->mesh->skin_deformers.count != 0 && skinned_mesh-- == 0) {
                selected = node;
                break;
            }
        }
        if (!selected) {
            return skinFailure("FBX has no such skinned mesh");
        }
        const auto &mesh = *selected->mesh;
        const auto &skin = *mesh.skin_deformers.data[0];
        if (mesh.skin_deformers.count != 1 || mesh.blend_deformers.count != 0 || mesh.cache_deformers.count != 0 ||
            skin.skinning_method != UFBX_SKINNING_METHOD_LINEAR || skin.clusters.count == 0 ||
            skin.clusters.count > 256) {
            return skinFailure("Unsupported FBX skin deformer");
        }
        const auto rig = readFbxRig(*scene, skin);
        const auto weights = readFbxWeights(skin);
        if (!rig || !weights) {
            return std::unexpected(rig ? weights.error() : rig.error());
        }
        const auto clips = readFbxClips(*scene, *rig);
        if (!clips) {
            return std::unexpected(clips.error());
        }
        SkinnedModelAsset model;
        for (const auto *cluster : skin.clusters) {
            model.palette.push_back({static_cast<std::uint16_t>(rig->indices[cluster->bone_node->typed_id]),
                                     toMatrix(cluster->geometry_to_bone)});
        }
        std::vector<std::uint32_t> triangles(mesh.max_face_triangles * 3);
        for (const auto &part : mesh.material_parts) {
            if (part.num_triangles == 0) {
                continue;
            }
            auto imported = importPart(*selected, part, triangles, *weights, &model.influences.emplace_back());
            if (!imported) {
                return std::unexpected(imported.error());
            }
            model.geometry.parts.push_back(std::move(*imported));
        }
        if (model.geometry.parts.empty()) {
            return skinFailure("FBX skin has no triangles");
        }
        return finishSkin(std::move(model), rig->joints, *clips);
    } catch (const std::bad_alloc &) {
        return skinFailure("Cannot allocate FBX skin");
    }
}
#endif

} // namespace star::asset_pipeline
