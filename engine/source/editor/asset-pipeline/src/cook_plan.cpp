#include "asset-pipeline/cook_plan.hpp"

#include <algorithm>
#include <new>
#include <utility>

namespace star::asset_pipeline {
namespace {

using ErrorCode = CookPlanErrorCode;

const std::string &assetType(const AssetLocation &location, const AssetMeta &meta) {
    return location.sub_asset_index ? meta.sub_assets[*location.sub_asset_index].type : meta.importer;
}

} // namespace

std::expected<CookPlan, CookPlanError> planCook(const AssetDatabase &database,
                                                const std::filesystem::path &startup_scene,
                                                std::span<const Guid> always_cook,
                                                const CookDependencyScanner &scan_dependencies) try {
    const auto *startup = database.findMeta(startup_scene);
    if (startup == nullptr) {
        return std::unexpected(
            CookPlanError{ErrorCode::MissingStartupScene, startup_scene, {}, {}, "Scene", "/StartupScene", {}});
    }
    if (!scan_dependencies) {
        return std::unexpected(
            CookPlanError{ErrorCode::MissingScanner, startup_scene, startup->guid, {}, startup->importer, {}, {}});
    }

    CookPlan plan;
    plan.startup_scene = startup->guid;
    std::vector<Guid> pending;
    const auto enqueue = [&](Guid guid, const AssetLocation &location) {
        if (plan.reachable.try_emplace(guid, CookAsset{location, {}}).second) {
            pending.push_back(guid);
        }
    };

    enqueue(startup->guid, *database.findAsset(startup->guid));
    for (std::size_t index = 0; index < always_cook.size(); ++index) {
        const auto guid = always_cook[index];
        const auto *location = database.findAsset(guid);
        if (location == nullptr) {
            return std::unexpected(CookPlanError{ErrorCode::MissingRequiredAsset,
                                                 {},
                                                 {},
                                                 {},
                                                 "ProjectSettings",
                                                 "/AlwaysCook/" + std::to_string(index),
                                                 guid});
        }
        enqueue(guid, *location);
    }

    for (std::size_t index = 0; index < pending.size(); ++index) {
        const auto guid = pending[index];
        auto &asset = plan.reachable.at(guid);
        const auto &meta = *database.findMeta(asset.location.source);
        auto references = scan_dependencies(guid, asset.location, meta);
        if (!references) {
            auto error = std::move(references.error());
            error.source = asset.location.source;
            error.asset = guid;
            if (error.type.empty()) {
                error.type = assetType(asset.location, meta);
            }
            return std::unexpected(std::move(error));
        }
        for (const auto &reference : *references) {
            const auto *location = database.findAsset(reference.target);
            if (location != nullptr) {
                asset.dependencies.push_back(reference.target);
                enqueue(reference.target, *location);
            } else if (reference.required) {
                return std::unexpected(
                    CookPlanError{ErrorCode::MissingRequiredAsset, asset.location.source, guid, reference.object,
                                  reference.type.empty() ? assetType(asset.location, meta) : reference.type,
                                  reference.field, reference.target});
            }
        }
        std::ranges::sort(asset.dependencies);
        const auto duplicates = std::ranges::unique(asset.dependencies);
        asset.dependencies.erase(duplicates.begin(), duplicates.end());
    }

    const auto record_unused = [&](Guid guid) {
        if (!plan.reachable.contains(guid)) {
            plan.unreferenced.push_back(guid);
        }
    };
    for (const auto &source : database.getSources()) {
        const auto &meta = *database.findMeta(source);
        record_unused(meta.guid);
        for (const auto &sub_asset : meta.sub_assets) {
            record_unused(sub_asset.guid);
        }
    }
    std::ranges::sort(plan.unreferenced);
    return plan;
} catch (const std::bad_alloc &) {
    return std::unexpected(CookPlanError{ErrorCode::AllocationFailed, {}, {}, {}, {}, {}, {}});
}

} // namespace star::asset_pipeline
