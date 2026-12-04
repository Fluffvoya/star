#include "test_support.hpp"

#include "asset-pipeline/convex_decomposition.hpp"

#ifdef STAR_TEST_COACD_PHYSICS
#include "physics/physics_scene_3d.hpp"
#endif

#include <array>
#include <filesystem>
#include <stdexcept>

namespace {

using namespace star::asset_pipeline;
using star::math::Vec3;

constexpr std::array tetra_vertices{Vec3{0, 0, 0}, Vec3{1, 0, 0}, Vec3{0, 1, 0}, Vec3{0, 0, 1}};
constexpr std::array<std::uint32_t, 12> tetra_indices{0, 2, 1, 0, 1, 3, 0, 3, 2, 1, 2, 3};
constexpr ConvexMeshView tetra{tetra_vertices, tetra_indices};

class TestBackend final : public ConvexDecompositionBackend {
  public:
    std::string_view identity = "test-backend-v1";
    mutable unsigned calls = 0;
    bool fail = false;

    std::string_view cacheIdentity() const noexcept override { return identity; }

    std::expected<std::vector<ConvexHullMesh>, ConvexDecompositionError>
    run(ConvexMeshView mesh, const ConvexDecompositionSettings &) const override {
        ++calls;
        if (fail) {
            throw std::runtime_error("Test backend failed");
        }
        return std::vector<ConvexHullMesh>{
            {{mesh.vertices.begin(), mesh.vertices.end()}, {mesh.indices.begin(), mesh.indices.end()}}};
    }
};

struct TestCache {
    std::filesystem::path path = std::filesystem::temp_directory_path() / star::Guid::generate().toString();
    DerivedDataCache cache{path};

    ~TestCache() {
        std::error_code error;
        if (std::filesystem::exists(path, error)) {
            for (const auto &entry : std::filesystem::directory_iterator(path, error)) {
                std::filesystem::remove(entry.path(), error);
            }
            std::filesystem::remove(path, error);
        }
    }
};

STAR_TEST(convexCacheUsesGeometrySettingsAndBackendIdentityAndRepairsInvalidEntries) {
    TestCache files;
    TestBackend backend;
    const auto first = decomposeConvex(tetra, {}, backend, &files.cache);
    STAR_CHECK(first && !first->cache_hit && backend.calls == 1);
    const auto hit = decomposeConvex(tetra, {}, backend, &files.cache);
    STAR_CHECK(hit && hit->cache_hit && backend.calls == 1 && hit->key == first->key);
    STAR_CHECK(hit->hulls.front().indices == first->hulls.front().indices);

    const auto changed = decomposeConvex(tetra, {.seed = 1}, backend, &files.cache);
    STAR_CHECK(changed && !changed->cache_hit && changed->key != first->key && backend.calls == 2);
    auto larger = tetra_vertices;
    larger[1].x *= 2.0F;
    const auto geometry = decomposeConvex({larger, tetra_indices}, {}, backend, &files.cache);
    STAR_CHECK(geometry && geometry->key != first->key && backend.calls == 3);
    backend.identity = "test-backend-v2";
    const auto replaced = decomposeConvex(tetra, {}, backend, &files.cache);
    STAR_CHECK(replaced && !replaced->cache_hit && replaced->key != first->key && backend.calls == 4);

    const std::array bad{std::byte{0xff}};
    STAR_CHECK(files.cache.store(replaced->key, bad));
    const auto repaired = decomposeConvex(tetra, {}, backend, &files.cache);
    STAR_CHECK(repaired && !repaired->cache_hit && backend.calls == 5);
    const auto repaired_hit = decomposeConvex(tetra, {}, backend, &files.cache);
    STAR_CHECK(repaired_hit && repaired_hit->cache_hit && backend.calls == 5);
}

STAR_TEST(convexDecompositionRejectsOpenMeshesAndNeverCachesFailedRuns) {
    TestCache files;
    TestBackend backend;
    auto open = tetra_indices;
    std::swap(open[0], open[1]);
    const auto mesh = decomposeConvex({tetra_vertices, open}, {}, backend, &files.cache);
    STAR_CHECK(!mesh && mesh.error().code == ConvexDecompositionErrorCode::InvalidMesh);
    const auto settings = decomposeConvex(tetra, {.search_depth = 0}, backend, &files.cache);
    STAR_CHECK(!settings && settings.error().code == ConvexDecompositionErrorCode::InvalidSettings);
    STAR_CHECK(backend.calls == 0);
    backend.fail = true;
    const auto error = decomposeConvex(tetra, {}, backend, &files.cache);
    STAR_CHECK(!error && error.error().code == ConvexDecompositionErrorCode::BackendFailure);
    STAR_CHECK(!std::filesystem::exists(files.path));
    backend.fail = false;
    const auto retried = decomposeConvex(tetra, {}, backend, &files.cache);
    STAR_CHECK(retried && !retried->cache_hit);
}

STAR_TEST(coacdSplitsAConcavePrismUsingTheDefaultBackend) {
    if (!isCoacdAvailable()) {
        const auto result = decomposeConvex(tetra);
        STAR_CHECK(!result && result.error().code == ConvexDecompositionErrorCode::BackendUnavailable);
        return;
    }
    const std::array<Vec3, 12> vertices{{{0, 0, 0},
                                         {2, 0, 0},
                                         {2, 1, 0},
                                         {1, 1, 0},
                                         {1, 2, 0},
                                         {0, 2, 0},
                                         {0, 0, 1},
                                         {2, 0, 1},
                                         {2, 1, 1},
                                         {1, 1, 1},
                                         {1, 2, 1},
                                         {0, 2, 1}}};
    std::vector<std::uint32_t> indices{0, 3, 1, 1, 3, 2, 0, 5, 3, 3, 5, 4, 6, 7, 9, 7, 8, 9, 6, 9, 11, 9, 10, 11};
    for (std::uint32_t side = 0; side < 6; ++side) {
        const auto next = (side + 1) % 6;
        indices.insert(indices.end(), {side, next, next + 6, side, next + 6, side + 6});
    }
    TestCache files;
    const auto result = decomposeConvex({vertices, indices}, {}, &files.cache);
    if (!result) {
        throw std::runtime_error(result.error().message);
    }
    STAR_CHECK(result->hulls.size() >= 2 && result->hulls.size() <= 16);
    const auto cached = decomposeConvex({vertices, indices}, {}, &files.cache);
    STAR_CHECK(cached && cached->cache_hit && cached->hulls.size() == result->hulls.size());

    // Imported render geometry can have duplicate positions across faces and material parts.
    star::StaticModelAsset render_model;
    for (std::size_t first = 0; first < indices.size(); first += 3) {
        auto &part = render_model.parts.emplace_back();
        for (std::size_t corner = 0; corner < 3; ++corner) {
            part.vertices.push_back({vertices[indices[first + corner]], {}, {}});
        }
        part.indices = {0, 1, 2};
    }
    const auto baked = decomposeModelConvex(render_model, {}, &files.cache);
    STAR_CHECK(baked && baked->hulls.size() > 1);
    const auto repeated = decomposeModelConvex(render_model, {}, &files.cache);
    STAR_CHECK(repeated && repeated->cache_hit);
    render_model.parts.pop_back();
    const auto open = decomposeModelConvex(render_model, {}, &files.cache);
    STAR_CHECK(!open && open.error().code == ConvexDecompositionErrorCode::InvalidMesh);
    const auto payload = writeConvexModel(repeated->hulls);
    STAR_CHECK(payload);
    const auto decoded = star::readModelAsset(*payload);
    STAR_CHECK(decoded && decoded->parts.size() == repeated->hulls.size());

#ifdef STAR_TEST_COACD_PHYSICS
    namespace p3 = star::physics3d;
    auto world = p3::PhysicsScene::create({});
    STAR_CHECK(world);
    p3::CompoundConvexCollider collider;
    for (const auto &hull : decoded->parts) {
        auto &part = collider.parts.emplace_back();
        for (const auto &vertex : hull.vertices) {
            part.points.push_back(vertex.position);
        }
    }
    p3::BodyDescriptor descriptor;
    descriptor.collider = std::move(collider);
    const auto body = world->createBody(descriptor);
    STAR_CHECK(body);
    const auto hit = world->raycast({1.6F, 0.4F, -1.0F}, {0.0F, 0.0F, 3.0F});
    STAR_CHECK(hit && hit->body == *body);
    STAR_CHECK(world->raycast({0.4F, 1.6F, -1.0F}, {0.0F, 0.0F, 3.0F}));
    STAR_CHECK(!world->raycast({1.6F, 1.6F, -1.0F}, {0.0F, 0.0F, 3.0F}));
#endif
}

} // namespace
