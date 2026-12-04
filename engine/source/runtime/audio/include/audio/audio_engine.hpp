#pragma once

#include "audio/export.hpp"
#include "core/math.hpp"
#include "core/slot_map.hpp"

#include <cstddef>
#include <cstdint>
#include <expected>
#include <filesystem>
#include <memory>
#include <span>

namespace star::audio {

namespace detail {
struct Voice;
}

using VoiceHandle = SlotMap<std::unique_ptr<detail::Voice>>::Handle;

enum class OutputMode : std::uint8_t { DefaultDevice, Offline };
enum class Bus : std::uint8_t { Master, Music, Sfx, Voice, UI };
enum class AudioError : std::uint8_t { InvalidArgument, AllocationFailed, DeviceUnavailable, BackendFailure };

struct VoiceSettings {
    Bus bus = Bus::Sfx;
    float gain = 1.0F;
    float pitch = 1.0F;
    bool loop = false;
    bool stream = false;
    bool spatial = false;
    math::Vec3 position;
    float min_distance = 1.0F;
    float max_distance = 100.0F;
};

class STAR_AUDIO_API AudioEngine final {
  public:
    static constexpr std::uint32_t sample_rate = 48'000;
    static constexpr std::uint32_t channel_count = 2;

    // Use and destroy the engine on the creating thread. The device owns its mixing thread.
    [[nodiscard]] static std::expected<AudioEngine, AudioError> create(OutputMode mode = OutputMode::DefaultDevice);

    AudioEngine(AudioEngine &&) noexcept;
    AudioEngine &operator=(AudioEngine &&) noexcept;
    ~AudioEngine();

    // Paths are native filesystem paths. The handle belongs to this engine and expires on stop or collection.
    [[nodiscard]] std::expected<VoiceHandle, AudioError> play(const std::filesystem::path &path,
                                                              const VoiceSettings &settings = {});
    // Decodes an encoded container held in memory. The engine copies the bytes, so the caller may
    // release them once the call returns. Used for AudioClip assets that keep their encoded payload.
    [[nodiscard]] std::expected<VoiceHandle, AudioError> playMemory(std::span<const std::byte> encoded,
                                                                    const VoiceSettings &settings = {});
    [[nodiscard]] bool stop(VoiceHandle handle);
    [[nodiscard]] bool isPlaying(VoiceHandle handle) const;
    [[nodiscard]] bool setPosition(VoiceHandle handle, math::Vec3 position);
    [[nodiscard]] bool setListener(math::Vec3 position, math::Vec3 forward, math::Vec3 up);
    [[nodiscard]] bool setBusGain(Bus bus, float gain);
    void collectFinished();

    // Mix interleaved stereo float PCM. Only available in Offline mode.
    [[nodiscard]] std::expected<std::size_t, AudioError> mix(std::span<float> samples);

  private:
    struct Impl;
    explicit AudioEngine(std::unique_ptr<Impl> impl);

    std::unique_ptr<Impl> m_impl;
};

} // namespace star::audio
