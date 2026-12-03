#include "world_audio.hpp"

#include <optional>
#include <utility>

namespace star {
namespace {

math::Vec3 xyz(math::Mat4::Vector4 vector) { return {vector.x, vector.y, vector.z}; }

bool active(const GameObject *object) {
    return object != nullptr && object->isActiveInHierarchy() && !object->isPendingDestroy();
}

} // namespace

World::AudioState::AudioState(audio::AudioEngine owned_engine) : engine(std::move(owned_engine)) {}

std::expected<void, SceneError> World::AudioState::synchronizeSource(const Scene &scene, const GameObject &object,
                                                                     const AudioSource &source, math::Vec3 position) {
    auto &voices = m_playback[&scene];
    auto [entry, inserted] = voices.try_emplace(object.getGuid());
    if (!inserted && entry->second.object == object.getHandle() && entry->second.configuration == source) {
        entry->second.seen = true;
        if (source.spatial && engine.isPlaying(entry->second.voice) &&
            !engine.setPosition(entry->second.voice, position)) {
            return std::unexpected(SceneError::InvalidComponent);
        }
        return {};
    }
    const auto clip = clips.find(source.clip);
    if (clip == clips.end() || source.bus > AudioOutputBus::UI) {
        if (inserted) {
            voices.erase(entry);
        }
        return std::unexpected(SceneError::InvalidComponent);
    }
    audio::VoiceSettings settings;
    constexpr audio::Bus buses[]{audio::Bus::Master, audio::Bus::Music, audio::Bus::Sfx, audio::Bus::Voice,
                                 audio::Bus::UI};
    settings.bus = buses[static_cast<std::size_t>(source.bus)];
    settings.gain = source.gain;
    settings.pitch = source.pitch;
    settings.loop = source.loop;
    settings.stream = source.stream;
    settings.spatial = source.spatial;
    settings.position = position;
    settings.min_distance = source.min_distance;
    settings.max_distance = source.max_distance;
    const auto voice = engine.play(clip->second, settings);
    if (!voice) {
        if (inserted) {
            voices.erase(entry);
        }
        return std::unexpected(voice.error() == audio::AudioError::InvalidArgument ? SceneError::InvalidComponent
                                                                                   : SceneError::CreationFailed);
    }
    static_cast<void>(engine.stop(entry->second.voice));
    entry->second = {object.getHandle(), source, *voice, true};
    return {};
}

std::expected<void, SceneError> World::AudioState::sync(std::span<const std::unique_ptr<Scene>> scenes) noexcept {
    struct Listener {
        Guid id;
        math::Mat4 matrix;
    };
    std::optional<Listener> listener;
    for (const auto &scene : scenes) {
        const auto result =
            scene->each<const AudioListener>([&](ObjectHandle handle, const AudioListener &component) noexcept {
                const auto *object = std::as_const(*scene).findObject(handle);
                if (component.enabled && active(object) && (!listener || object->getGuid() < listener->id)) {
                    listener = Listener{object->getGuid(), object->getWorldTransform().matrix};
                }
            });
        if (!result) {
            return result;
        }
    }
    const auto columns = listener ? listener->matrix.columns : math::Mat4::identity().columns;
    if (!engine.setListener(xyz(columns[3]), -xyz(columns[2]), xyz(columns[1]))) {
        return std::unexpected(SceneError::InvalidComponent);
    }

    for (auto &[scene, voices] : m_playback) {
        for (auto &[guid, voice] : voices) {
            voice.seen = false;
        }
    }
    std::expected<void, SceneError> status;
    for (const auto &scene : scenes) {
        const auto result =
            scene->each<const AudioSource>([&](ObjectHandle handle, const AudioSource &source) noexcept {
                const auto *object = std::as_const(*scene).findObject(handle);
                if (!source.play_on_start || !active(object)) {
                    return;
                }
                try {
                    const auto updated =
                        synchronizeSource(*scene, *object, source, xyz(object->getWorldTransform().matrix.columns[3]));
                    if (status && !updated) {
                        status = updated;
                    }
                } catch (...) {
                    status = std::unexpected(SceneError::ResourceExhausted);
                }
            });
        if (status && !result) {
            status = result;
        }
    }
    for (auto &[scene, voices] : m_playback) {
        std::erase_if(voices, [this](const auto &entry) {
            if (entry.second.seen) {
                return false;
            }
            static_cast<void>(engine.stop(entry.second.voice));
            return true;
        });
    }
    engine.collectFinished();
    return status;
}

void World::AudioState::removeScene(const Scene &scene) noexcept {
    const auto found = m_playback.find(&scene);
    if (found == m_playback.end()) {
        return;
    }
    for (const auto &[guid, voice] : found->second) {
        static_cast<void>(engine.stop(voice.voice));
    }
    m_playback.erase(found);
}

void World::AudioState::stopAll() noexcept {
    while (!m_playback.empty()) {
        removeScene(*m_playback.begin()->first);
    }
}

std::expected<void, audio::AudioError> World::enableAudio(audio::OutputMode mode) noexcept {
    if (isBusy()) {
        return std::unexpected(audio::AudioError::InvalidArgument);
    }
    try {
        auto engine = audio::AudioEngine::create(mode);
        if (!engine) {
            return std::unexpected(engine.error());
        }
        m_audio = std::make_unique<AudioState>(std::move(*engine));
        return {};
    } catch (...) {
        return std::unexpected(audio::AudioError::AllocationFailed);
    }
}

bool World::registerAudioClip(Guid clip, const std::filesystem::path &path) noexcept {
    if (!m_audio || isBusy() || !clip.isValid() || path.empty()) {
        return false;
    }
    try {
        return m_audio->clips.try_emplace(clip, path).second;
    } catch (...) {
        return false;
    }
}

std::expected<std::size_t, audio::AudioError> World::mixAudio(std::span<float> samples) noexcept {
    if (!m_audio || isBusy()) {
        return std::unexpected(audio::AudioError::InvalidArgument);
    }
    return m_audio->engine.mix(samples);
}

} // namespace star
