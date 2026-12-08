#pragma once

#include "asset/asset_manager.hpp"
#include "scene/world.hpp"

#include <map>

namespace star {

struct World::AudioState {
    explicit AudioState(audio::AudioEngine engine);
    std::expected<void, SceneError> sync(std::span<const std::unique_ptr<Scene>> scenes) noexcept;
    // Resolves and retains every AudioSource clip so playback does not decode on the first tick.
    std::expected<void, SceneError> preload(std::span<const std::unique_ptr<Scene>> scenes) noexcept;
    void removeScene(const Scene &scene) noexcept;
    void stopAll() noexcept;

    audio::AudioEngine engine;
    // Non-owning. Set by World::setAssetManager and must outlive the world.
    AssetManager *assets = nullptr;
    std::map<Guid, AssetHandle<AudioClipAsset>> clips;
    // Populated by the deprecated World::registerAudioClip path only.
    std::map<Guid, std::filesystem::path> paths;

  private:
    struct Playback {
        ObjectHandle object;
        AudioSource configuration;
        audio::VoiceHandle voice;
        bool seen = false;
    };

    // Null when the GUID is unknown. A failed asset load is reported to the caller as an invalid component.
    [[nodiscard]] const AssetHandle<AudioClipAsset> *resolveClip(Guid guid);
    [[nodiscard]] const std::filesystem::path *resolvePath(Guid guid) const;
    std::expected<void, SceneError> synchronizeSource(const Scene &scene, const GameObject &object,
                                                      const AudioSource &source, math::Vec3 position);
    std::map<const Scene *, std::map<Guid, Playback>> m_playback;
};

} // namespace star
