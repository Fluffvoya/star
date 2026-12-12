#include "asset-pipeline/model_importer.hpp"
#include "asset-pipeline/texture_importer.hpp"

#ifdef STAR_WITH_SKELETAL_IMPORT
#include "skin_import_internal.hpp"
#endif

#include <fastgltf/core.hpp>
#include <fastgltf/tools.hpp>

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <limits>
#include <map>
#include <numeric>
#include <utility>

namespace star::asset_pipeline {
namespace {

std::unexpected<ModelImportError> invalid(std::string message) {
    return std::unexpected(ModelImportError{std::move(message)});
}

std::expected<std::vector<std::byte>, ModelImportError> readExternal(const fastgltf::sources::URI &external,
                                                                     const GltfBufferResolver &resolver) {
    const auto path = external.uri.path();
    const auto local_path = external.uri.fspath();
    if (!resolver || !external.uri.isLocalPath() || local_path.has_root_path() || path.empty() ||
        path.find_first_of("\\:") != std::string_view::npos || path.find('\0') != std::string_view::npos ||
        std::ranges::find(local_path, "..") != local_path.end() || external.fileByteOffset != 0) {
        return invalid("Unsupported or unresolved external glTF resource");
    }
    return resolver(path);
}

std::span<const std::byte> dataBytes(const fastgltf::DataSource &source) {
    return std::visit(
        [](const auto &data) -> std::span<const std::byte> {
            if constexpr (requires { data.bytes.size(); }) {
                return {data.bytes.data(), data.bytes.size()};
            }
            return {};
        },
        source);
}

std::expected<void, ModelImportError> resolveBuffers(fastgltf::Asset &asset, const GltfBufferResolver &resolver) {
    for (auto &buffer : asset.buffers) {
        if (const auto *external = std::get_if<fastgltf::sources::URI>(&buffer.data)) {
            auto bytes = readExternal(*external, resolver);
            if (!bytes) {
                return std::unexpected(std::move(bytes.error()));
            }
            buffer.data = fastgltf::sources::Vector{std::move(*bytes)};
        }
        if (dataBytes(buffer.data).size() < buffer.byteLength) {
            return invalid("glTF buffer is shorter than its declared length");
        }
    }
    return {};
}

std::expected<ImportedTexture, ModelImportError> importImage(const fastgltf::Asset &asset, std::size_t index,
                                                             TextureUsage usage, const GltfBufferResolver &resolver) {
    const auto &image = asset.images[index];
    std::vector<std::byte> owned;
    auto bytes = dataBytes(image.data);
    if (const auto *buffer = std::get_if<fastgltf::sources::BufferView>(&image.data)) {
        const auto &view = asset.bufferViews[buffer->bufferViewIndex];
        const auto &source = asset.buffers[view.bufferIndex];
        if (view.byteOffset > source.byteLength || view.byteLength > source.byteLength - view.byteOffset) {
            return invalid("glTF image exceeds the buffer boundaries");
        }
        bytes = dataBytes(source.data).subspan(view.byteOffset, view.byteLength);
    } else if (const auto *external = std::get_if<fastgltf::sources::URI>(&image.data)) {
        auto loaded = readExternal(*external, resolver);
        if (!loaded) {
            return std::unexpected(std::move(loaded.error()));
        }
        owned = std::move(*loaded);
        bytes = owned;
    }
    auto texture = importTexture(bytes, {usage, true});
    if (!texture) {
        return invalid("Cannot decode glTF image " + std::to_string(index) + ": " + texture.error().message);
    }
    return std::move(*texture);
}

class MaterialTextures {
  public:
    MaterialTextures(ImportedStaticModel &model, const fastgltf::Asset &asset, const GltfBufferResolver &resolver)
        : m_model(model), m_asset(asset), m_resolve(resolver) {}

    std::expected<std::optional<std::size_t>, ModelImportError>
    import(const fastgltf::Optional<fastgltf::TextureInfo> &info, TextureUsage usage) {
        if (!info) {
            return std::nullopt;
        }
        if (info->texCoordIndex != 0) {
            return invalid("Only TEXCOORD_0 is supported for glTF material textures");
        }
        const auto &texture = m_asset.textures[info->textureIndex];
        if (!texture.imageIndex) {
            return invalid("glTF material texture is missing an image");
        }
        const auto key = std::pair{*texture.imageIndex, usage};
        if (const auto cached = m_cached.find(key); cached != m_cached.end()) {
            return cached->second;
        }
        auto imported = importImage(m_asset, key.first, usage, m_resolve);
        if (!imported) {
            return std::unexpected(std::move(imported.error()));
        }
        const auto index = m_model.textures.size();
        m_model.textures.push_back(std::move(*imported));
        m_cached.emplace(key, index);
        return index;
    }

  private:
    ImportedStaticModel &m_model;
    const fastgltf::Asset &m_asset;
    const GltfBufferResolver &m_resolve;
    std::map<std::pair<std::size_t, TextureUsage>, std::size_t> m_cached;
};

const fastgltf::Accessor *findAccessor(const fastgltf::Asset &asset, const fastgltf::Primitive &primitive,
                                       std::string_view attribute) {
    const auto it = primitive.findAttribute(attribute);
    return it == primitive.attributes.end() ? nullptr : &asset.accessors[it->accessorIndex];
}

bool accessorFits(const fastgltf::Asset &asset, const fastgltf::Accessor &accessor, fastgltf::AccessorType type) {
    if (accessor.type != type || !accessor.bufferViewIndex || accessor.sparse || !accessor.count) {
        return false;
    }
    const auto &view = asset.bufferViews[*accessor.bufferViewIndex];
    const auto &buffer = asset.buffers[view.bufferIndex];
    const auto element_size = fastgltf::getElementByteSize(type, accessor.componentType);
    const auto stride = view.byteStride.value_or(element_size);
    return element_size != 0 && stride >= element_size && view.byteOffset <= buffer.byteLength &&
           view.byteLength <= buffer.byteLength - view.byteOffset && accessor.byteOffset <= view.byteLength &&
           element_size <= view.byteLength - accessor.byteOffset &&
           accessor.count - 1 <= (view.byteLength - accessor.byteOffset - element_size) / stride;
}

bool finite(math::Vector3 vector) {
    return std::isfinite(vector.x) && std::isfinite(vector.y) && std::isfinite(vector.z);
}

std::expected<StaticMeshPart, ModelImportError>
importPrimitive(const fastgltf::Asset &asset, const fastgltf::Mesh &mesh, const fastgltf::Primitive &primitive,
                const fastgltf::math::fmat4x4 &transform, MaterialTextures *textures) {
    if (primitive.type != fastgltf::PrimitiveType::Triangles || !primitive.targets.empty()) {
        return invalid("Static glTF importer requires triangle primitives without morph targets");
    }
    const auto *positions = findAccessor(asset, primitive, "POSITION");
    const auto *normals = findAccessor(asset, primitive, "NORMAL");
    const auto *uvs = findAccessor(asset, primitive, "TEXCOORD_0");
    using fastgltf::AccessorType;
    using fastgltf::ComponentType;
    if (!positions || !accessorFits(asset, *positions, AccessorType::Vec3) ||
        positions->componentType != ComponentType::Float ||
        positions->count > std::numeric_limits<std::uint32_t>::max()) {
        return invalid("Invalid glTF position accessor");
    }
    if (normals && (!accessorFits(asset, *normals, AccessorType::Vec3) || normals->count != positions->count ||
                    normals->componentType != ComponentType::Float)) {
        return invalid("Invalid glTF normal accessor");
    }
    if (uvs && (!accessorFits(asset, *uvs, AccessorType::Vec2) || uvs->count != positions->count ||
                (uvs->componentType != ComponentType::Float && (!(uvs->componentType == ComponentType::UnsignedByte ||
                                                                  uvs->componentType == ComponentType::UnsignedShort) ||
                                                                !uvs->normalized)))) {
        return invalid("Invalid glTF texture coordinate accessor");
    }

    StaticMeshPart output;
    output.name = mesh.name;
    if (primitive.materialIndex) {
        const auto &material = asset.materials[*primitive.materialIndex];
        output.material_name = material.name;
        const auto &pbr = material.pbrData;
        const auto &base = pbr.baseColorFactor;
        auto &parameters = output.material.emplace();
        parameters.base_color = {base[0], base[1], base[2], base[3]};
        parameters.metallic = pbr.metallicFactor;
        parameters.roughness = pbr.roughnessFactor;
        if (material.alphaMode == fastgltf::AlphaMode::Mask) {
            parameters.blend = MaterialBlendMode::Masked;
            parameters.alpha_cutoff = material.alphaCutoff;
        } else if (material.alphaMode == fastgltf::AlphaMode::Blend) {
            parameters.blend = MaterialBlendMode::Transparent;
        }
        parameters.shading = material.unlit ? MaterialShadingModel::Unlit : MaterialShadingModel::Lit;
        parameters.double_sided = material.doubleSided;
        if (textures) {
            if ((pbr.baseColorTexture || pbr.metallicRoughnessTexture) && !uvs) {
                return invalid("Textured glTF primitive is missing TEXCOORD_0");
            }
            auto color = textures->import(pbr.baseColorTexture, TextureUsage::Color);
            if (!color) {
                return std::unexpected(std::move(color.error()));
            }
            auto metallic_roughness = textures->import(pbr.metallicRoughnessTexture, TextureUsage::Linear);
            if (!metallic_roughness) {
                return std::unexpected(std::move(metallic_roughness.error()));
            }
            parameters.base_color_texture = *color;
            parameters.metallic_roughness_texture = *metallic_roughness;
        }
    } else {
        output.material.emplace();
    }
    output.vertices.resize(positions->count);
    if (primitive.indicesAccessor) {
        const auto &indices = asset.accessors[*primitive.indicesAccessor];
        if (!accessorFits(asset, indices, AccessorType::Scalar) || indices.normalized ||
            (indices.componentType != ComponentType::UnsignedByte &&
             indices.componentType != ComponentType::UnsignedShort &&
             indices.componentType != ComponentType::UnsignedInt)) {
            return invalid("Invalid glTF index accessor");
        }
        output.indices.resize(indices.count);
        fastgltf::copyFromAccessor<std::uint32_t>(asset, indices, output.indices.data());
    } else {
        output.indices.resize(positions->count);
        std::iota(output.indices.begin(), output.indices.end(), std::uint32_t{0});
    }
    if (output.indices.size() % 3 != 0 ||
        std::ranges::any_of(output.indices, [&](auto index) { return index >= output.vertices.size(); })) {
        return invalid("Invalid glTF triangle indices");
    }

    const math::Vector3 x{transform[0][0], transform[0][1], transform[0][2]};
    const math::Vector3 y{transform[1][0], transform[1][1], transform[1][2]};
    const math::Vector3 z{transform[2][0], transform[2][1], transform[2][2]};
    const math::Vector3 translation{transform[3][0], transform[3][1], transform[3][2]};
    const auto normal_x = math::cross(y, z);
    const auto normal_y = math::cross(z, x);
    const auto normal_z = math::cross(x, y);
    const bool mirrored = math::dot(x, normal_x) < 0.0F;

    fastgltf::iterateAccessorWithIndex<fastgltf::math::fvec3>(
        asset, *positions, [&](const fastgltf::math::fvec3 &position, std::size_t index) {
            output.vertices[index].position = x * position[0] + y * position[1] + z * position[2] + translation;
        });
    if (normals) {
        fastgltf::iterateAccessorWithIndex<fastgltf::math::fvec3>(
            asset, *normals, [&](const fastgltf::math::fvec3 &normal, std::size_t index) {
                const auto transformed = normal_x * normal[0] + normal_y * normal[1] + normal_z * normal[2];
                output.vertices[index].normal = math::normalize(mirrored ? -transformed : transformed);
            });
    }
    if (uvs) {
        fastgltf::iterateAccessorWithIndex<fastgltf::math::fvec2>(
            asset, *uvs,
            [&](const fastgltf::math::fvec2 &uv, std::size_t index) { output.vertices[index].uv = {uv[0], uv[1]}; });
    }
    for (std::size_t index = 0; index < output.indices.size(); index += 3) {
        if (mirrored) {
            std::swap(output.indices[index + 1], output.indices[index + 2]);
        }
        if (!normals) {
            auto &a = output.vertices[output.indices[index]];
            auto &b = output.vertices[output.indices[index + 1]];
            auto &c = output.vertices[output.indices[index + 2]];
            const auto face_normal = math::cross(b.position - a.position, c.position - a.position);
            a.normal = a.normal + face_normal;
            b.normal = b.normal + face_normal;
            c.normal = c.normal + face_normal;
        }
    }
    for (auto &vertex : output.vertices) {
        if (!normals) {
            vertex.normal = math::normalize(vertex.normal);
        }
        if (!finite(vertex.position) || !finite(vertex.normal) || !std::isfinite(vertex.uv.x) ||
            !std::isfinite(vertex.uv.y)) {
            return invalid("glTF mesh contains a non-finite attribute");
        }
    }
    return output;
}

std::expected<void, ModelImportError> appendMesh(ImportedStaticModel &output, const fastgltf::Asset &asset,
                                                 const fastgltf::Mesh &mesh, const fastgltf::math::fmat4x4 &transform,
                                                 MaterialTextures *textures) {
    for (const auto &primitive : mesh.primitives) {
        auto part = importPrimitive(asset, mesh, primitive, transform, textures);
        if (!part) {
            return std::unexpected(std::move(part.error()));
        }
        output.parts.push_back(std::move(*part));
    }
    return {};
}

std::expected<fastgltf::Asset, ModelImportError> parseGltfSource(std::span<const std::byte> source) {
    if (source.empty()) {
        return invalid("Empty glTF source");
    }
    auto bytes = fastgltf::GltfDataBuffer::FromBytes(source.data(), source.size());
    if (bytes.error() != fastgltf::Error::None) {
        return invalid(std::string(fastgltf::getErrorMessage(bytes.error())));
    }
    fastgltf::Parser parser;
    auto parsed = parser.loadGltf(bytes.get(), {});
    if (parsed.error() != fastgltf::Error::None) {
        return invalid(std::string(fastgltf::getErrorMessage(parsed.error())));
    }
    auto &asset = parsed.get();
    if (const auto validation = fastgltf::validate(asset); validation != fastgltf::Error::None) {
        return invalid(std::string(fastgltf::getErrorMessage(validation)));
    }
    return std::move(asset);
}

std::expected<fastgltf::Asset, ModelImportError> parseGltf(std::span<const std::byte> source,
                                                         const GltfBufferResolver &resolve_buffer) {
    auto parsed = parseGltfSource(source);
    if (!parsed) {
        return std::unexpected(std::move(parsed.error()));
    }
    if (auto resolved = resolveBuffers(*parsed, resolve_buffer); !resolved) {
        return std::unexpected(std::move(resolved.error()));
    }
    return parsed;
}

std::expected<ImportedStaticModel, ModelImportError>
importGltfModel(std::span<const std::byte> source, const GltfBufferResolver &resolve_buffer, bool import_textures) {
    const auto parsed = parseGltf(source, resolve_buffer);
    if (!parsed) {
        return std::unexpected(parsed.error());
    }
    const auto &asset = *parsed;
    ImportedStaticModel model;
    MaterialTextures material_textures(model, asset, resolve_buffer);
    auto *textures = import_textures ? &material_textures : nullptr;
    const fastgltf::math::fmat4x4 identity;
    if (asset.scenes.empty()) {
        for (const auto &mesh : asset.meshes) {
            if (auto result = appendMesh(model, asset, mesh, identity, textures); !result) {
                return std::unexpected(std::move(result.error()));
            }
        }
    } else {
        struct NodeInstance {
            std::size_t index;
            fastgltf::math::fmat4x4 parent;
        };
        std::vector<NodeInstance> pending;
        const auto scene_index = asset.defaultScene.value_or(0);
        if (scene_index >= asset.scenes.size()) {
            return invalid("Invalid glTF default scene index");
        }
        const auto &scene = asset.scenes[scene_index];
        for (auto it = scene.nodeIndices.rbegin(); it != scene.nodeIndices.rend(); ++it) {
            pending.push_back({*it, identity});
        }
        std::vector<bool> visited(asset.nodes.size());
        while (!pending.empty()) {
            const auto instance = pending.back();
            pending.pop_back();
            if (instance.index >= visited.size() || visited[instance.index]) {
                return invalid("Invalid glTF node graph");
            }
            visited[instance.index] = true;
            const auto &node = asset.nodes[instance.index];
            const auto transform = fastgltf::getTransformMatrix(node, instance.parent);
            if (node.skinIndex) {
                return invalid("Skinned glTF nodes require a non-static importer");
            }
            if (node.meshIndex) {
                if (auto result = appendMesh(model, asset, asset.meshes[*node.meshIndex], transform, textures);
                    !result) {
                    return std::unexpected(std::move(result.error()));
                }
            }
            for (auto it = node.children.rbegin(); it != node.children.rend(); ++it) {
                pending.push_back({*it, transform});
            }
        }
    }
    if (model.parts.empty()) {
        return invalid("glTF contains no triangle geometry");
    }
    return model;
}

#ifdef STAR_WITH_SKELETAL_IMPORT
struct GltfRig {
    std::vector<SourceJoint> joints;
    std::vector<std::int16_t> indices;
};

std::expected<GltfRig, ModelImportError> readRig(const fastgltf::Asset &asset, const fastgltf::Skin &skin) {
    std::vector<std::size_t> parent(asset.nodes.size(), asset.nodes.size());
    for (std::size_t index = 0; index < asset.nodes.size(); ++index) {
        for (const auto child : asset.nodes[index].children) {
            if (parent[child] != asset.nodes.size()) {
                return invalid("glTF skeletal node has multiple parents");
            }
            parent[child] = index;
        }
    }
    GltfRig rig{{}, std::vector<std::int16_t>(parent.size(), -1)};
    std::vector<bool> tracing(parent.size());
    for (auto node : skin.joints) {
        std::vector<std::size_t> chain;
        while (node < parent.size() && rig.indices[node] < 0) {
            if (tracing[node] || chain.size() + rig.joints.size() >= 1024) {
                return invalid("Invalid glTF skeleton ancestry");
            }
            tracing[node] = true;
            chain.push_back(node);
            node = parent[node];
        }
        while (!chain.empty()) {
            const auto index = chain.back();
            chain.pop_back();
            tracing[index] = false;
            const auto &source = asset.nodes[index].transform;
            fastgltf::TRS transform;
            if (const auto *trs = std::get_if<fastgltf::TRS>(&source)) {
                transform = *trs;
            } else {
                fastgltf::math::decomposeTransformMatrix(std::get<fastgltf::math::fmat4x4>(source), transform.scale,
                                                         transform.rotation, transform.translation);
            }
            const auto &t = transform.translation;
            const auto &r = transform.rotation;
            const auto &s = transform.scale;
            const SourceJoint joint{"node-" + std::to_string(index),
                                    parent[index] == parent.size() ? static_cast<std::int16_t>(-1)
                                                                   : rig.indices[parent[index]],
                                    {{t[0], t[1], t[2]}, {r[0], r[1], r[2], r[3]}, {s[0], s[1], s[2]}}};
            rig.indices[index] = static_cast<std::int16_t>(rig.joints.size());
            rig.joints.push_back(joint);
        }
    }
    return rig;
}

template <typename Vector, typename Target, typename Convert>
bool readKeys(const fastgltf::Asset &asset, const fastgltf::AnimationSampler &sampler, fastgltf::AccessorType type,
              Target &output, Convert convert, float &duration) {
    if (!output.empty()) {
        return false;
    }
    using enum fastgltf::AnimationInterpolation;
    const auto &input = asset.accessors[sampler.inputAccessor];
    const auto &values = asset.accessors[sampler.outputAccessor];
    const std::size_t count = input.count;
    if (!accessorFits(asset, input, fastgltf::AccessorType::Scalar) || !accessorFits(asset, values, type) ||
        input.componentType != fastgltf::ComponentType::Float ||
        values.componentType != fastgltf::ComponentType::Float || count > 65536 ||
        values.count != count * (sampler.interpolation == CubicSpline ? 3 : 1)) {
        return false;
    }
    std::vector<float> times(count);
    std::vector<Vector> keys(values.count);
    fastgltf::copyFromAccessor<float>(asset, input, times.data());
    fastgltf::copyFromAccessor<Vector>(asset, values, keys.data());
    if (!std::ranges::all_of(times, [](float time) { return std::isfinite(time) && time >= 0.0F; }) ||
        std::ranges::adjacent_find(times, std::greater_equal<float>{}) != times.end()) {
        return false;
    }
    duration = std::max(duration, times.back());
    if (sampler.interpolation != CubicSpline) {
        output.reserve(count);
        for (std::size_t index = 0; index < count; ++index) {
            if (sampler.interpolation == Step && index > 0) {
                const auto previous = std::nextafter(times[index], times[index - 1]);
                if (previous > times[index - 1]) {
                    output.push_back({previous, convert(keys[index - 1])});
                }
            }
            output.push_back({times[index], convert(keys[index])});
        }
        return true;
    }

    output.push_back({times.front(), convert(keys[1])});
    for (std::size_t index = 1; index < count; ++index) {
        const auto left = times[index - 1];
        const auto right = times[index];
        const auto interval = right - left;
        if (interval > 3600.0F) {
            return false;
        }
        const auto steps = static_cast<unsigned>(std::ceil(interval * 60.0F));
        if (steps + output.size() > 65536) {
            return false;
        }
        for (unsigned step = 1; step < steps; ++step) {
            const auto u = static_cast<float>(step) / static_cast<float>(steps);
            const auto time = std::lerp(left, right, u);
            if (time > output.back().time && time < right) {
                const auto u2 = u * u;
                const auto u3 = u2 * u;
                Vector value;
                for (std::size_t component = 0; component < (type == fastgltf::AccessorType::Vec3 ? 3U : 4U);
                     ++component) {
                    value[component] = keys[index * 3 - 2][component] * (2 * u3 - 3 * u2 + 1) +
                                       keys[index * 3 - 1][component] * (interval * (u3 - 2 * u2 + u)) +
                                       keys[index * 3 + 1][component] * (-2 * u3 + 3 * u2) +
                                       keys[index * 3][component] * (interval * (u3 - u2));
                }
                output.push_back({time, convert(value)});
            }
        }
        output.push_back({right, convert(keys[index * 3 + 1])});
    }
    return true;
}

std::expected<std::vector<SourceAnimation>, ModelImportError> readClips(const fastgltf::Asset &asset,
                                                                        const GltfRig &rig) {
    std::vector<SourceAnimation> clips;
    for (const auto &source : asset.animations) {
        SourceAnimation clip{std::string(source.name), 0.0F, std::vector<SourceJointTrack>(rig.joints.size())};
        bool animated = false;
        const auto vector = [](const auto &value) { return math::Vec3{value[0], value[1], value[2]}; };
        const auto quaternion = [](const auto &value) { return math::Quat{value[0], value[1], value[2], value[3]}; };
        using enum fastgltf::AnimationPath;
        for (const auto &channel : source.channels) {
            if (!channel.nodeIndex || rig.indices[*channel.nodeIndex] < 0 || channel.path == Weights) {
                continue;
            }
            animated = true;
            auto &track = clip.tracks[static_cast<std::size_t>(rig.indices[*channel.nodeIndex])];
            const auto &sampler = source.samplers[channel.samplerIndex];
            const auto vector_type = fastgltf::AccessorType::Vec3;
            bool valid = false;
            if (channel.path == Translation) {
                valid = readKeys<fastgltf::math::fvec3>(asset, sampler, vector_type, track.translations, vector,
                                                        clip.duration);
            } else if (channel.path == Scale) {
                valid =
                    readKeys<fastgltf::math::fvec3>(asset, sampler, vector_type, track.scales, vector, clip.duration);
            } else if (channel.path == Rotation) {
                valid = readKeys<fastgltf::math::fvec4>(asset, sampler, fastgltf::AccessorType::Vec4, track.rotations,
                                                        quaternion, clip.duration);
            }
            if (!valid) {
                return invalid("Invalid glTF skeletal animation sampler");
            }
        }
        if (animated) {
            clip.duration = std::max(clip.duration, 1.0F / 60.0F);
            if (clip.name.empty()) {
                clip.name = "clip-" + std::to_string(clips.size());
            }
            clips.push_back(std::move(clip));
        }
    }
    return clips;
}

std::expected<std::vector<SkinWeights>, ModelImportError> readWeights(const fastgltf::Asset &asset,
                                                                      const fastgltf::Primitive &primitive,
                                                                      std::size_t vertex_count,
                                                                      std::size_t palette_count) {
    using fastgltf::AccessorType;
    using fastgltf::ComponentType;
    const std::array sets{std::pair{"JOINTS_0", "WEIGHTS_0"}, std::pair{"JOINTS_1", "WEIGHTS_1"}};
    std::vector<std::array<SourceInfluence, 8>> raw(vertex_count);
    std::size_t filled = 0;
    for (const auto &[joint_name, weight_name] : sets) {
        const auto *joints = findAccessor(asset, primitive, joint_name);
        const auto *weights = findAccessor(asset, primitive, weight_name);
        if (!joints && !weights && filled != 0) {
            break;
        }
        const auto unsigned_data = [](ComponentType type) {
            return type == ComponentType::UnsignedByte || type == ComponentType::UnsignedShort;
        };
        if (!joints || !weights || !accessorFits(asset, *joints, AccessorType::Vec4) ||
            !accessorFits(asset, *weights, AccessorType::Vec4) || joints->count != vertex_count ||
            weights->count != vertex_count || joints->normalized || !unsigned_data(joints->componentType) ||
            (weights->componentType != ComponentType::Float &&
             !(weights->normalized && unsigned_data(weights->componentType)))) {
            return invalid("Invalid glTF joint and weight accessors");
        }
        for (std::size_t vertex = 0; vertex < vertex_count; ++vertex) {
            const auto ids = fastgltf::getAccessorElement<fastgltf::math::u16vec4>(asset, *joints, vertex);
            const auto values = fastgltf::getAccessorElement<fastgltf::math::fvec4>(asset, *weights, vertex);
            for (std::size_t influence = 0; influence < 4; ++influence) {
                if (ids[influence] >= palette_count || !std::isfinite(values[influence]) || values[influence] < 0.0F) {
                    return invalid("Invalid glTF skin influence");
                }
                raw[vertex][filled + influence] = {static_cast<std::uint8_t>(ids[influence]), values[influence]};
            }
        }
        filled += 4;
    }
    std::vector<SkinWeights> result;
    result.reserve(vertex_count);
    for (auto &vertex : raw) {
        const auto packed = packSkinWeights(std::span(vertex).first(filled));
        if (!packed) {
            return invalid("glTF skin vertex has no influence");
        }
        result.push_back(*packed);
    }
    return result;
}

math::Mat4 toMatrix(const fastgltf::math::fmat4x4 &matrix) {
    math::Mat4 result;
    for (std::size_t index = 0; index < result.columns.size(); ++index) {
        result.columns[index] = {matrix[index][0], matrix[index][1], matrix[index][2], matrix[index][3]};
    }
    return result;
}
#endif

} // namespace

std::expected<std::map<std::string, std::vector<std::byte>, std::less<>>, ModelImportError>
readGltfExternalResources(std::span<const std::byte> source, const GltfBufferResolver &resolve_resource) {
    auto parsed = parseGltfSource(source);
    if (!parsed) {
        return std::unexpected(std::move(parsed.error()));
    }
    std::map<std::string, std::vector<std::byte>, std::less<>> resources;
    const auto collect = [&](const auto &items) -> std::expected<void, ModelImportError> {
        for (const auto &item : items) {
            const auto *external = std::get_if<fastgltf::sources::URI>(&item.data);
            if (external == nullptr || resources.contains(external->uri.path())) {
                continue;
            }
            auto bytes = readExternal(*external, resolve_resource);
            if (!bytes) {
                return std::unexpected(std::move(bytes.error()));
            }
            resources.emplace(external->uri.path(), std::move(*bytes));
        }
        return {};
    };
    if (auto collected = collect(parsed->buffers); !collected) {
        return std::unexpected(std::move(collected.error()));
    }
    if (auto collected = collect(parsed->images); !collected) {
        return std::unexpected(std::move(collected.error()));
    }
    return resources;
}

std::expected<ImportedStaticModel, ModelImportError> importGltfStaticModel(std::span<const std::byte> source,
                                                                           const GltfBufferResolver &resolve_buffer) {
    return importGltfModel(source, resolve_buffer, false);
}

std::expected<ImportedStaticModel, ModelImportError>
importGltfTexturedModel(std::span<const std::byte> source, const GltfBufferResolver &resolve_resource) {
    return importGltfModel(source, resolve_resource, true);
}

#ifdef STAR_WITH_SKELETAL_IMPORT
std::expected<ImportedSkinnedModel, ModelImportError> importGltfSkinnedModel(std::span<const std::byte> source,
                                                                             const GltfBufferResolver &resolver,
                                                                             std::size_t skinned_mesh) {
    try {
        auto parsed = parseGltf(source, resolver);
        if (!parsed) {
            return std::unexpected(parsed.error());
        }
        const auto &asset = *parsed;
        const fastgltf::Node *selected = nullptr;
        for (const auto &node : asset.nodes) {
            if (node.skinIndex && node.meshIndex && skinned_mesh-- == 0) {
                selected = &node;
                break;
            }
        }
        if (!selected) {
            return invalid("glTF has no such skinned mesh");
        }
        const auto &skin = asset.skins[*selected->skinIndex];
        if (skin.joints.empty() || skin.joints.size() > 256) {
            return invalid("glTF skin exceeds joint palette capacity");
        }
        const auto rig = readRig(asset, skin);
        if (!rig) {
            return std::unexpected(rig.error());
        }
        const auto clips = readClips(asset, *rig);
        if (!clips) {
            return std::unexpected(clips.error());
        }
        SkinnedModelAsset model;
        for (const auto joint : skin.joints) {
            model.palette.push_back({static_cast<std::uint16_t>(rig->indices[joint]), math::Mat4::identity()});
        }
        if (skin.inverseBindMatrices) {
            const auto &binds = asset.accessors[*skin.inverseBindMatrices];
            if (!accessorFits(asset, binds, fastgltf::AccessorType::Mat4) || binds.count != model.palette.size() ||
                binds.componentType != fastgltf::ComponentType::Float) {
                return invalid("Invalid glTF inverse bind matrices");
            }
            fastgltf::iterateAccessorWithIndex<fastgltf::math::fmat4x4>(
                asset, binds,
                [&](const auto &matrix, auto index) { model.palette[index].inverse_bind = toMatrix(matrix); });
        }
        MaterialTextures textures(model.geometry, asset, resolver);
        const auto &mesh = asset.meshes[*selected->meshIndex];
        for (const auto &primitive : mesh.primitives) {
            auto part = importPrimitive(asset, mesh, primitive, fastgltf::math::fmat4x4{}, &textures);
            if (!part) {
                return std::unexpected(part.error());
            }
            auto weights = readWeights(asset, primitive, part->vertices.size(), model.palette.size());
            if (!weights) {
                return std::unexpected(weights.error());
            }
            model.geometry.parts.push_back(std::move(*part));
            model.influences.push_back(std::move(*weights));
        }
        return finishSkin(std::move(model), rig->joints, *clips);
    } catch (const std::bad_alloc &) {
        return invalid("Cannot allocate glTF skin");
    }
}
#endif

} // namespace star::asset_pipeline
