#pragma once

#include "scene/world.hpp"

#include <map>

namespace star {

struct World::AudioState {
    explicit AudioState(audio::AudioEngine engine);
    std::expected<void, SceneError> sync(std::span<const std::unique_ptr<Scene>> scenes) noexcept;
    void removeScene(const Scene &scene) noexcept;
    void stopAll() noexcept;

    audio::AudioEngine engine;
    std::map<Guid, std::filesystem::path> clips;

  private:
    struct Playback {
        ObjectHandle object;
        AudioSource configuration;
        audio::VoiceHandle voice;
        bool seen = false;
    };

    std::expected<void, SceneError> synchronizeSource(const Scene &scene, const GameObject &object,
                                                      const AudioSource &source, math::Vec3 position);
    std::map<const Scene *, std::map<Guid, Playback>> m_playback;
};

} // namespace star
