#include "asset-pipeline/convex_decomposition.hpp"

#ifdef STAR_WITH_COACD
#include <CoACD/coacd.h>
#endif

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <limits>
#include <map>
#include <stdexcept>
#include <utility>

namespace star::asset_pipeline {
namespace {

using Error = ConvexDecompositionErrorCode;
constexpr std::uint32_t cache_format = 1;

auto failure(Error code, std::string message) {
    return std::unexpected(ConvexDecompositionError{code, std::move(message)});
}

bool isValid(const ConvexDecompositionSettings &settings) {
    return std::isfinite(settings.concavity) && settings.concavity > 0.0F && settings.concavity <= 1.0F &&
           settings.max_hulls > 0 && settings.max_hulls <= 1024 && settings.max_vertices_per_hull >= 4 &&
           settings.max_vertices_per_hull <= 256 && settings.samples >= 100 && settings.samples <= 100'000 &&
           settings.search_nodes > 0 && settings.search_nodes <= 1000 && settings.search_iterations > 0 &&
           settings.search_iterations <= 10'000 && settings.search_depth >= 2 && settings.search_depth <= 7;
}

bool isValidMesh(ConvexMeshView mesh) {
    constexpr auto max_index = static_cast<std::size_t>(std::numeric_limits<int>::max());
    if (mesh.vertices.size() < 4 || mesh.vertices.size() > max_index || mesh.indices.size() < 12 ||
        mesh.indices.size() > max_index || mesh.indices.size() % 3 != 0) {
        return false;
    }
    return std::ranges::all_of(
               mesh.vertices,
               [](math::Vec3 v) { return std::isfinite(v.x) && std::isfinite(v.y) && std::isfinite(v.z); }) &&
           std::ranges::all_of(mesh.indices, [&mesh](auto index) { return index < mesh.vertices.size(); });
}

bool hasClosedSurface(ConvexMeshView mesh) {
    struct EdgeUse {
        unsigned count = 0;
        int orientation = 0;
    };
    std::map<std::pair<std::uint32_t, std::uint32_t>, EdgeUse> edges;
    const auto origin = mesh.vertices.front();
    double volume = 0.0;
    for (std::size_t index = 0; index < mesh.indices.size(); index += 3) {
        const auto triangle = mesh.indices.subspan(index, 3);
        const auto first = mesh.vertices[triangle[0]];
        const auto second = mesh.vertices[triangle[1]];
        const auto third = mesh.vertices[triangle[2]];
        const auto normal = math::cross(second - first, third - first);
        const auto area_squared = math::lengthSquared(normal);
        if (!std::isfinite(area_squared) || area_squared <= 0.0F) {
            return false;
        }
        volume += (static_cast<double>(first.x) - origin.x) * normal.x +
                  (static_cast<double>(first.y) - origin.y) * normal.y +
                  (static_cast<double>(first.z) - origin.z) * normal.z;
        for (std::size_t side = 0; side < 3; ++side) {
            const auto a = triangle[side];
            const auto b = triangle[(side + 1) % 3];
            auto &edge = edges[{std::min(a, b), std::max(a, b)}];
            if (++edge.count > 2) {
                return false;
            }
            edge.orientation += a < b ? 1 : -1;
        }
    }
    return std::isfinite(volume) && volume != 0.0 && std::ranges::all_of(edges, [](const auto &edge) {
               return edge.second.count == 2 && edge.second.orientation == 0;
           });
}

void writeWord(std::vector<std::byte> &data, std::uint32_t word) {
    for (unsigned shift = 0; shift < 32; shift += 8) {
        data.push_back(static_cast<std::byte>((word >> shift) & 0xffU));
    }
}

void writeMesh(std::vector<std::byte> &data, ConvexMeshView mesh) {
    writeWord(data, static_cast<std::uint32_t>(mesh.vertices.size()));
    writeWord(data, static_cast<std::uint32_t>(mesh.indices.size()));
    for (const auto vertex : mesh.vertices) {
        writeWord(data, std::bit_cast<std::uint32_t>(vertex.x));
        writeWord(data, std::bit_cast<std::uint32_t>(vertex.y));
        writeWord(data, std::bit_cast<std::uint32_t>(vertex.z));
    }
    for (const auto index : mesh.indices) {
        writeWord(data, index);
    }
}

DerivedDataKey makeKey(ConvexMeshView mesh, const ConvexDecompositionSettings &settings, std::string_view backend) {
    std::vector<std::byte> data;
    for (const auto word : {cache_format, std::bit_cast<std::uint32_t>(settings.concavity), settings.max_hulls,
                            settings.max_vertices_per_hull, settings.samples, settings.search_nodes,
                            settings.search_iterations, settings.search_depth, settings.seed}) {
        writeWord(data, word);
    }
    writeMesh(data, mesh);
    constexpr std::string_view domain = "star-convex-ddc-v1";
    const std::array fields{fingerprintDerivedDataInput(std::as_bytes(std::span(domain))),
                            fingerprintDerivedDataInput(std::as_bytes(std::span(backend))),
                            fingerprintDerivedDataInput(data)};
    return fingerprintDerivedDataInput(std::as_bytes(std::span(fields)));
}

std::uint32_t takeWord(std::span<const std::byte> &data) {
    std::uint32_t word = 0;
    for (unsigned index = 0; index < 4; ++index) {
        word |= std::to_integer<std::uint32_t>(data[index]) << (index * 8);
    }
    data = data.subspan(4);
    return word;
}

std::optional<std::vector<ConvexHullMesh>> decode(std::span<const std::byte> data,
                                                  const ConvexDecompositionSettings &settings) {
    constexpr std::size_t checksum_size = DerivedDataKey{}.size();
    if (data.size() < 8 + checksum_size) {
        return std::nullopt;
    }
    const auto checksum = data.last(checksum_size);
    data = data.first(data.size() - checksum_size);
    if (!std::ranges::equal(checksum, fingerprintDerivedDataInput(data)) || takeWord(data) != cache_format) {
        return std::nullopt;
    }
    const auto hull_count = takeWord(data);
    if (hull_count == 0 || hull_count > settings.max_hulls) {
        return std::nullopt;
    }
    std::vector<ConvexHullMesh> hulls;
    for (std::uint32_t hull_index = 0; hull_index < hull_count; ++hull_index) {
        if (data.size() < 8) {
            return std::nullopt;
        }
        const auto vertices = takeWord(data);
        const auto indices = takeWord(data);
        if (vertices < 4 || vertices > settings.max_vertices_per_hull || indices < 12 ||
            indices > (2U * vertices - 4U) * 3U || data.size() < (vertices * 3U + indices) * 4U) {
            return std::nullopt;
        }
        auto &hull = hulls.emplace_back();
        for (std::uint32_t vertex = 0; vertex < vertices; ++vertex) {
            const auto x = std::bit_cast<float>(takeWord(data));
            const auto y = std::bit_cast<float>(takeWord(data));
            const auto z = std::bit_cast<float>(takeWord(data));
            hull.vertices.push_back({x, y, z});
        }
        for (std::uint32_t index = 0; index < indices; ++index) {
            hull.indices.push_back(takeWord(data));
        }
        if (!isValidMesh({hull.vertices, hull.indices}) || !hasClosedSurface({hull.vertices, hull.indices})) {
            return std::nullopt;
        }
    }
    return data.empty() ? std::optional(std::move(hulls)) : std::nullopt;
}

#ifdef STAR_WITH_COACD
class CoacdBackend final : public ConvexDecompositionBackend {
  public:
    std::string_view cacheIdentity() const noexcept override { return "coacd-1.0.14-cdt-ec03b30-serial-v1"; }

    std::expected<std::vector<ConvexHullMesh>, ConvexDecompositionError>
    run(ConvexMeshView mesh, const ConvexDecompositionSettings &settings) const override {
        coacd::Mesh input;
        input.vertices.reserve(mesh.vertices.size());
        input.indices.reserve(mesh.indices.size() / 3);
        for (const auto vertex : mesh.vertices) {
            input.vertices.push_back({vertex.x, vertex.y, vertex.z});
        }
        for (std::size_t index = 0; index < mesh.indices.size(); index += 3) {
            input.indices.push_back({static_cast<int>(mesh.indices[index]), static_cast<int>(mesh.indices[index + 1]),
                                     static_cast<int>(mesh.indices[index + 2])});
        }
        const auto meshes = coacd::CoACD(
            input, settings.concavity, static_cast<int>(settings.max_hulls), "off", 50,
            static_cast<int>(settings.samples), static_cast<int>(settings.search_nodes),
            static_cast<int>(settings.search_iterations), static_cast<int>(settings.search_depth), false, true, true,
            static_cast<int>(settings.max_vertices_per_hull), false, 0.0, "ch", settings.seed, false);
        std::vector<ConvexHullMesh> results;
        for (const auto &source : meshes) {
            auto &hull = results.emplace_back();
            for (const auto &point : source.vertices) {
                hull.vertices.push_back(
                    {static_cast<float>(point[0]), static_cast<float>(point[1]), static_cast<float>(point[2])});
            }
            for (const auto &triangle : source.indices) {
                for (const int index : triangle) {
                    hull.indices.push_back(static_cast<std::uint32_t>(index));
                }
            }
        }
        return results;
    }
};
#endif

} // namespace

ConvexDecompositionBackend::~ConvexDecompositionBackend() = default;

bool isCoacdAvailable() noexcept {
#ifdef STAR_WITH_COACD
    return true;
#else
    return false;
#endif
}

std::expected<ConvexDecompositionResult, ConvexDecompositionError>
decomposeConvex([[maybe_unused]] ConvexMeshView mesh, [[maybe_unused]] const ConvexDecompositionSettings &settings,
                [[maybe_unused]] const DerivedDataCache *cache) {
#ifdef STAR_WITH_COACD
    return decomposeConvex(mesh, settings, CoacdBackend{}, cache);
#else
    return failure(Error::BackendUnavailable, "CoACD is disabled in this build");
#endif
}

std::expected<ConvexDecompositionResult, ConvexDecompositionError>
decomposeConvex(ConvexMeshView mesh, const ConvexDecompositionSettings &settings,
                const ConvexDecompositionBackend &backend, const DerivedDataCache *cache) {
    try {
        if (!isValid(settings) || backend.cacheIdentity().empty()) {
            return failure(Error::InvalidSettings, "Invalid convex decomposition settings or backend identity");
        }
        if (!isValidMesh(mesh) || !hasClosedSurface(mesh)) {
            return failure(Error::InvalidMesh, "Expected a closed, consistently wound indexed triangle mesh");
        }
        const auto key = makeKey(mesh, settings, backend.cacheIdentity());
        if (cache != nullptr) {
            const auto payload = cache->read(key);
            if (!payload) {
                return failure(Error::CacheIo, "Cannot read convex decomposition cache");
            }
            if (*payload) {
                if (auto hulls = decode(**payload, settings)) {
                    return ConvexDecompositionResult{std::move(*hulls), key, true};
                }
            }
        }
        auto hulls = backend.run(mesh, settings);
        if (!hulls) {
            return std::unexpected(std::move(hulls.error()));
        }
        if (hulls->empty() || hulls->size() > settings.max_hulls) {
            return failure(Error::BackendFailure, "The backend returned an invalid hull count");
        }
        std::vector<std::byte> data;
        writeWord(data, cache_format);
        writeWord(data, static_cast<std::uint32_t>(hulls->size()));
        for (const auto &hull : *hulls) {
            const ConvexMeshView view{hull.vertices, hull.indices};
            if (hull.vertices.size() > settings.max_vertices_per_hull || !isValidMesh(view) ||
                !hasClosedSurface(view) || hull.indices.size() > (hull.vertices.size() * 2 - 4) * 3) {
                return failure(Error::BackendFailure, "The backend returned invalid hull geometry");
            }
            writeMesh(data, view);
        }
        if (cache != nullptr) {
            const auto checksum = fingerprintDerivedDataInput(data);
            data.insert(data.end(), checksum.begin(), checksum.end());
            if (!cache->store(key, data)) {
                return failure(Error::CacheIo, "Cannot publish convex decomposition cache");
            }
        }
        return ConvexDecompositionResult{std::move(*hulls), key, false};
    } catch (const std::exception &error) {
        return failure(Error::BackendFailure, error.what());
    } catch (...) {
        return failure(Error::BackendFailure, "Convex decomposition failed");
    }
}

std::expected<ConvexDecompositionResult, ConvexDecompositionError>
decomposeModelConvex(const StaticModelAsset &model, const ConvexDecompositionSettings &settings,
                     const DerivedDataCache *cache) {
    try {
        constexpr auto limit = static_cast<std::size_t>(std::numeric_limits<int>::max());
        std::map<std::array<float, 3>, std::uint32_t> welded;
        std::vector<math::Vec3> vertices;
        std::vector<std::uint32_t> indices;
        for (const auto &part : model.parts) {
            if (part.indices.size() % 3 != 0 || part.indices.size() > limit - indices.size()) {
                return failure(Error::InvalidMesh, "Model has invalid triangle indices");
            }
            for (const auto index : part.indices) {
                if (index >= part.vertices.size()) {
                    return failure(Error::InvalidMesh, "Model has an out-of-range vertex index");
                }
                const auto position = part.vertices[index].position;
                if (!std::isfinite(position.x) || !std::isfinite(position.y) || !std::isfinite(position.z)) {
                    return failure(Error::InvalidMesh, "Model has a non-finite position");
                }
                const auto [entry, added] = welded.try_emplace(
                    std::array{position.x, position.y, position.z}, static_cast<std::uint32_t>(vertices.size()));
                if (added) {
                    vertices.push_back(position);
                }
                indices.push_back(entry->second);
            }
        }
        return decomposeConvex({vertices, indices}, settings, cache);
    } catch (const std::exception &error) {
        return failure(Error::BackendFailure, error.what());
    }
}

std::expected<std::vector<std::byte>, ModelAssetError> writeConvexModel(std::span<const ConvexHullMesh> hulls) {
    StaticModelAsset model;
    model.parts.reserve(hulls.size());
    for (const auto &hull : hulls) {
        StaticMeshPart part;
        part.name = "Hull " + std::to_string(model.parts.size() + 1);
        part.vertices.reserve(hull.vertices.size());
        for (const auto position : hull.vertices) {
            part.vertices.push_back({position, {}, {}});
        }
        part.indices = hull.indices;
        model.parts.push_back(std::move(part));
    }
    return writeModelAsset(model);
}

} // namespace star::asset_pipeline
