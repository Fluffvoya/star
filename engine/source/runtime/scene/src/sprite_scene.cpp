#include "scene/sprite_scene.hpp"

#include "scene/scene.hpp"

#include <algorithm>
#include <utility>

namespace star {
namespace {

SpriteSceneError error(SpriteSceneErrorCode code, ObjectHandle object, const SpriteRenderer2D &renderer) {
    return {code, object, renderer.atlas, renderer.region};
}

const SpriteAtlasBinding *findBinding(std::span<const SpriteAtlasBinding> atlases, Guid atlas) {
    const auto found =
        std::ranges::find_if(atlases, [atlas](const SpriteAtlasBinding &binding) { return binding.atlas == atlas; });
    return found == atlases.end() ? nullptr : &*found;
}

} // namespace

std::expected<std::vector<renderer::Sprite>, SpriteSceneError>
buildAtlasSpriteScene(Scene &scene, std::span<const SpriteAtlasBinding> atlases) {
    std::vector<renderer::Sprite> sprites;
    std::expected<void, SpriteSceneError> status;
    const auto visited =
        scene.each<const SpriteRenderer2D>([&](ObjectHandle handle, const SpriteRenderer2D &renderer) noexcept {
            if (!status) {
                return;
            }
            try {
                const auto *object = scene.findObject(handle);
                const auto *transform = scene.findWorldTransform(handle);
                if (object == nullptr || object->isPendingDestroy() || transform == nullptr) {
                    return;
                }
                const auto *binding = findBinding(atlases, renderer.atlas);
                if (binding == nullptr || binding->asset == nullptr) {
                    status = std::unexpected(error(SpriteSceneErrorCode::MissingAtlas, handle, renderer));
                    return;
                }
                const auto *region = findSpriteRegion(*binding->asset, renderer.region);
                if (region == nullptr) {
                    status = std::unexpected(error(SpriteSceneErrorCode::MissingRegion, handle, renderer));
                    return;
                }
                if (region->page >= binding->page_textures.size()) {
                    status = std::unexpected(error(SpriteSceneErrorCode::MissingPageTexture, handle, renderer));
                    return;
                }
                renderer::SpritePlacement placement;
                placement.origin = {transform->matrix.columns[3].x, transform->matrix.columns[3].y};
                // A region supplies its own rectangle, pivot and pixel size. The component fields stay
                // the low level entry for sprites that have no region.
                placement.pixels_per_unit = renderer.pixels_per_unit;
                placement.tint = renderer.tint;
                placement.layer = renderer.layer;
                placement.order = renderer.order;
                auto sprite = renderer::spriteFromRegion(*binding->asset, *region, placement);
                if (!sprite) {
                    status = std::unexpected(error(SpriteSceneErrorCode::InvalidRegion, handle, renderer));
                    return;
                }
                sprite->style.texture = binding->page_textures[region->page];
                sprites.push_back(*sprite);
            } catch (const std::bad_alloc &) {
                status = std::unexpected(error(SpriteSceneErrorCode::AllocationFailed, handle, renderer));
            } catch (...) {
                status = std::unexpected(error(SpriteSceneErrorCode::QueryFailed, handle, renderer));
            }
        });
    if (!visited) {
        return std::unexpected(SpriteSceneError{SpriteSceneErrorCode::QueryFailed, {}, {}, {}});
    }
    if (!status) {
        return std::unexpected(status.error());
    }
    return sprites;
}

} // namespace star
