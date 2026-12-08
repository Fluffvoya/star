#include "animation/skeletal_animation.hpp"
#include "asset-pipeline/skinned_model_importer.hpp"
#include "test_support.hpp"

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>

namespace {
using namespace star;
using namespace star::asset_pipeline;

constexpr std::string_view gltf = R"(
{
  "asset":{"version":"2.0"},
  "scene":0,
  "scenes":[{"nodes":[0,2]}],
  "nodes":[{"children":[1]},{"name":"bone"},{"mesh":0,"skin":0}],
  "skins":[{"joints":[1]}],
  "meshes":[{"primitives":[{"attributes":{"POSITION":0,"JOINTS_0":1,"WEIGHTS_0":2}}]}],
  "animations":[{"name":"slide","samplers":[{"input":3,"output":4}],"channels":[{"sampler":0,"target":{"node":1,"path":"translation"}}]}],
  "buffers":[{"uri":"vertices.bin","byteLength":92}],
  "bufferViews":[{"buffer":0,"byteLength":36},{"buffer":0,"byteOffset":36,"byteLength":12},
      {"buffer":0,"byteOffset":48,"byteLength":12},{"buffer":0,"byteOffset":60,"byteLength":8},
      {"buffer":0,"byteOffset":68,"byteLength":24}],
  "accessors":[{"bufferView":0,"componentType":5126,"count":3,"type":"VEC3","min":[0,0,0],"max":[1,1,0]},
      {"bufferView":1,"componentType":5121,"count":3,"type":"VEC4"},
      {"bufferView":2,"componentType":5121,"count":3,"type":"VEC4","normalized":true},
      {"bufferView":3,"componentType":5126,"count":2,"type":"SCALAR","min":[0],"max":[2]},
      {"bufferView":4,"componentType":5126,"count":2,"type":"VEC3"}]
}
)";

constexpr std::string_view fbx = R"(
; FBX 7.4.0 project file
FBXHeaderExtension: {
    FBXHeaderVersion: 1003
    FBXVersion: 7400
}
GlobalSettings: {
    Version: 1000
    Properties70: {
        P: "UpAxis", "int", "Integer", "",1
        P: "UpAxisSign", "int", "Integer", "",1
        P: "FrontAxis", "int", "Integer", "",2
        P: "FrontAxisSign", "int", "Integer", "",1
        P: "CoordAxis", "int", "Integer", "",0
        P: "CoordAxisSign", "int", "Integer", "",1
        P: "UnitScaleFactor", "double", "Number", "",1
    }
}
Objects: {
    Geometry: 100, "Geometry::Triangle", "Mesh" {
        Vertices: *9 { a: 0,0,0,100,0,0,0,100,0 }
        PolygonVertexIndex: *3 { a: 0,1,-3 }
    }
    Model: 200, "Model::Triangle", "Mesh" {
        Version: 232
    }
    Model: 300, "Model::Bone", "LimbNode" {
        Version: 232
        Properties70: {
            P: "Lcl Translation", "Lcl Translation", "", "A",0,0,0
        }
    }
    Deformer: 400, "Deformer::Skin", "Skin" {
        Version: 101
        SkinningType: "Linear"
    }
    Deformer: 410, "SubDeformer::Bone", "Cluster" {
        Version: 100
        Indexes: *3 { a: 0,1,2 }
        Weights: *3 { a: 1,1,1 }
        Transform: *16 { a: 1,0,0,0,0,1,0,0,0,0,1,0,0,0,0,1 }
        TransformLink: *16 { a: 1,0,0,0,0,1,0,0,0,0,1,0,0,0,0,1 }
    }
    AnimationStack: 500, "AnimStack::Slide", "" {
        Properties70: {
            P: "LocalStart", "KTime", "Time", "",0
            P: "LocalStop", "KTime", "Time", "",92372316000
        }
    }
    AnimationLayer: 510, "AnimLayer::Layer", "" { }
    AnimationCurveNode: 520, "AnimCurveNode::T", "" {
        Properties70: {
            P: "d|X", "Number", "", "A",0
            P: "d|Y", "Number", "", "A",0
            P: "d|Z", "Number", "", "A",0
        }
    }
    AnimationCurve: 530, "AnimCurve::TX", "" {
        Default: 0
        KeyVer: 4008
        KeyTime: *2 { a: 0,92372316000 }
        KeyValueFloat: *2 { a: 0,200 }
        KeyAttrFlags: *1 { a: 4 }
        KeyAttrDataFloat: *4 { a: 0,0,0,0 }
        KeyAttrRefCount: *1 { a: 2 }
    }
}
Connections: {
    C: "OO",100,200
    C: "OO",200,0
    C: "OO",300,0
    C: "OO",400,100
    C: "OO",410,400
    C: "OO",300,410
    C: "OO",510,500
    C: "OO",520,510
    C: "OP",520,300,"Lcl Translation"
    C: "OP",530,520,"d|X"
}
)";

auto resolver(bool truncated = false) {
    return [truncated](std::string_view path) -> std::expected<std::vector<std::byte>, ModelImportError> {
        if (path != "vertices.bin") {
            return std::unexpected(ModelImportError{"Unexpected external buffer"});
        }
        std::vector<std::byte> bytes;
        const auto append = [&](float value) {
            const auto bits = std::bit_cast<std::uint32_t>(value);
            for (unsigned shift = 0; shift < 32; shift += 8) {
                bytes.push_back(static_cast<std::byte>((bits >> shift) & 255));
            }
        };
        for (const float value : {0.F, 0.F, 0.F, 1.F, 0.F, 0.F, 0.F, 1.F, 0.F}) {
            append(value);
        }
        bytes.resize(60);
        for (const auto index : {48U, 52U, 56U}) {
            bytes[index] = std::byte{255};
        }
        for (const float value : {0.F, 2.F, 0.F, 0.F, 0.F, 2.F, 0.F, 0.F}) {
            append(value);
        }
        if (truncated) {
            bytes.pop_back();
        }
        return bytes;
    };
}

void verifySkin(const ImportedSkinnedModel &imported) {
    STAR_CHECK(imported.model.geometry.parts.size() == 1 && imported.model.palette.size() == 1);
    const auto archive = writeSkinnedModel(imported.model);
    STAR_CHECK(archive);
    const auto model = readSkinnedModel(*archive);
    STAR_CHECK(model && imported.animation.clips.size() == 1);
    STAR_CHECK(!readSkinnedModel(std::span(*archive).first(archive->size() - 1)));
    const auto skeleton = Skeleton::load(imported.animation.skeleton);
    const auto clip = AnimationClip::load(imported.animation.clips.front());
    STAR_CHECK(skeleton && clip);
    SkeletalPlayer player(*skeleton);
    const auto rest = player.sample({});
    STAR_CHECK(rest);
    const auto bound = skinVertices(*model, 0, *rest);
    STAR_CHECK(bound);
    const SkeletalLayer layer{&*clip, 1.0F, 1.0F, {}};
    const auto pose = player.sample(std::span(&layer, 1));
    STAR_CHECK(pose);
    const auto posed = skinVertices(*model, 0, *pose);
    STAR_CHECK(posed && posed->size() == 3);
    for (std::size_t index = 0; index < posed->size(); ++index) {
        STAR_CHECK(std::abs((*posed)[index].position.x - (*bound)[index].position.x - 1.0F) < 0.02F);
    }
}

STAR_TEST(skinnedModelImportsGltfAnimationAndDeformsCookedMesh) {
    const auto source = std::as_bytes(std::span(gltf));
    const auto imported = importGltfSkinnedModel(source, resolver());
    STAR_CHECK(imported && imported->clip_names.size() == 1 && imported->clip_names.front() == "slide");
    verifySkin(*imported);
    STAR_CHECK(!importGltfSkinnedModel(source, resolver(true)));
    STAR_CHECK(!importGltfSkinnedModel(source, resolver(), 1));
}

STAR_TEST(skinnedModelImportsFbxAnimationAndDeformsCookedMesh) {
    const auto source = std::as_bytes(std::span(fbx));
    const auto imported = importFbxSkinnedModel(source);
    STAR_CHECK(imported && imported->clip_names.size() == 1 && imported->clip_names.front() == "Slide");
    verifySkin(*imported);
    STAR_CHECK(!importFbxSkinnedModel(source, 1));
}

} // namespace
