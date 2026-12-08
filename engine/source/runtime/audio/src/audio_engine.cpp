#include "audio/audio_engine.hpp"

#include "core/tracked_allocator.hpp"

#include <miniaudio.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <limits>
#include <new>
#include <utility>
#include <vector>

namespace star::audio {
namespace {

constexpr std::size_t bus_count = 5;

struct alignas(std::max_align_t) AllocationHeader {
    std::size_t bytes;
};

void *allocateAudio(std::size_t size, void *context) {
    if (size > std::numeric_limits<std::size_t>::max() - sizeof(AllocationHeader)) {
        return nullptr;
    }
    const std::size_t bytes = size + sizeof(AllocationHeader);
    auto allocation = static_cast<TrackedAllocator *>(context)->allocate(bytes, MemTag::Audio);
    if (!allocation) {
        return nullptr;
    }
    auto *header = std::construct_at(static_cast<AllocationHeader *>(*allocation), AllocationHeader{bytes});
    return header + 1;
}

void freeAudio(void *memory, void *context) {
    if (memory != nullptr) {
        auto *header = static_cast<AllocationHeader *>(memory) - 1;
        static_cast<TrackedAllocator *>(context)->deallocate(header, header->bytes, MemTag::Audio);
    }
}

void *reallocateAudio(void *memory, std::size_t size, void *context) {
    if (size == 0) {
        freeAudio(memory, context);
        return nullptr;
    }
    auto *replacement = allocateAudio(size, context);
    if (replacement != nullptr && memory != nullptr) {
        const auto *header = static_cast<const AllocationHeader *>(memory) - 1;
        std::memcpy(replacement, memory, std::min(size, header->bytes - sizeof(AllocationHeader)));
        freeAudio(memory, context);
    }
    return replacement;
}

bool isFinite(math::Vec3 value) { return std::isfinite(value.x) && std::isfinite(value.y) && std::isfinite(value.z); }

bool isGainValid(float gain) { return std::isfinite(gain) && gain >= 0.0F; }

bool isSettingsValid(const VoiceSettings &settings) {
    return static_cast<std::size_t>(settings.bus) < bus_count && isGainValid(settings.gain) &&
           std::isfinite(settings.pitch) && settings.pitch > 0.0F && isFinite(settings.position) &&
           std::isfinite(settings.min_distance) && std::isfinite(settings.max_distance) &&
           settings.min_distance > 0.0F && settings.max_distance >= settings.min_distance;
}

void applySettings(ma_sound &sound, const VoiceSettings &settings) {
    ma_sound_set_volume(&sound, settings.gain);
    ma_sound_set_pitch(&sound, settings.pitch);
    ma_sound_set_looping(&sound, settings.loop);
    if (settings.spatial) {
        ma_sound_set_min_distance(&sound, settings.min_distance);
        ma_sound_set_max_distance(&sound, settings.max_distance);
        ma_sound_set_position(&sound, settings.position.x, settings.position.y, settings.position.z);
    }
}

} // namespace

namespace detail {

struct Voice {
    ma_sound sound{};
    ma_decoder decoder{};
    // Memory playback keeps its own copy because the decoder reads from it while the voice lives.
    std::vector<std::byte> encoded;
    bool has_decoder = false;
    bool initialized = false;

    ~Voice() {
        if (initialized) {
            ma_sound_uninit(&sound);
        }
        if (has_decoder) {
            ma_decoder_uninit(&decoder);
        }
    }
};

} // namespace detail

struct AudioEngine::Impl {
    TrackedAllocator allocator;
    ma_engine engine{};
    OutputMode output = OutputMode::Offline;
    bool initialized = false;
    std::array<ma_sound_group, bus_count - 1> groups{};
    std::size_t group_count = 0;
    SlotMap<std::unique_ptr<detail::Voice>> voices;

    ~Impl() {
        if (!initialized) {
            return;
        }
        if (output == OutputMode::DefaultDevice) {
            ma_engine_stop(&engine);
        }
        voices.clear();
        while (group_count > 0) {
            ma_sound_group_uninit(&groups[--group_count]);
        }
        ma_engine_uninit(&engine);
    }

    ma_sound_group *getGroup(Bus bus) {
        return bus == Bus::Master ? nullptr : &groups[static_cast<std::size_t>(bus) - 1];
    }
};

AudioEngine::AudioEngine(std::unique_ptr<Impl> impl) : m_impl(std::move(impl)) {}
AudioEngine::AudioEngine(AudioEngine &&) noexcept = default;
AudioEngine &AudioEngine::operator=(AudioEngine &&) noexcept = default;
AudioEngine::~AudioEngine() = default;

std::expected<AudioEngine, AudioError> AudioEngine::create(OutputMode mode) {
    if (mode != OutputMode::DefaultDevice && mode != OutputMode::Offline) {
        return std::unexpected(AudioError::InvalidArgument);
    }
    auto impl = std::unique_ptr<Impl>(new (std::nothrow) Impl);
    if (!impl) {
        return std::unexpected(AudioError::AllocationFailed);
    }
    impl->output = mode;
    auto config = ma_engine_config_init();
    config.noDevice = mode == OutputMode::Offline;
    config.noAutoStart = true;
    config.channels = channel_count;
    config.sampleRate = sample_rate;
    config.allocationCallbacks = {&impl->allocator, allocateAudio, reallocateAudio, freeAudio};
    const auto result = ma_engine_init(&config, &impl->engine);
    if (result != MA_SUCCESS) {
        if (result == MA_OUT_OF_MEMORY) {
            return std::unexpected(AudioError::AllocationFailed);
        }
        return std::unexpected(config.noDevice ? AudioError::BackendFailure : AudioError::DeviceUnavailable);
    }
    impl->initialized = true;
    for (auto &group : impl->groups) {
        if (ma_sound_group_init(&impl->engine, MA_SOUND_FLAG_NO_SPATIALIZATION, nullptr, &group) != MA_SUCCESS) {
            return std::unexpected(AudioError::BackendFailure);
        }
        ++impl->group_count;
    }
    if (mode == OutputMode::DefaultDevice) {
        auto *device = ma_engine_get_device(&impl->engine);
        if (device == nullptr || ma_device_get_context(device)->backend == ma_backend_null ||
            ma_engine_start(&impl->engine) != MA_SUCCESS) {
            return std::unexpected(AudioError::DeviceUnavailable);
        }
    }
    return AudioEngine(std::move(impl));
}

std::expected<VoiceHandle, AudioError> AudioEngine::play(const std::filesystem::path &path,
                                                         const VoiceSettings &settings) {
    if (!m_impl || path.empty() || path.native().find(std::filesystem::path::value_type{}) != path.native().npos ||
        !isSettingsValid(settings)) {
        return std::unexpected(AudioError::InvalidArgument);
    }
    auto voice = std::unique_ptr<detail::Voice>(new (std::nothrow) detail::Voice);
    if (!voice) {
        return std::unexpected(AudioError::AllocationFailed);
    }
    ma_uint32 flags = settings.stream ? MA_SOUND_FLAG_STREAM : MA_SOUND_FLAG_DECODE;
    if (!settings.spatial) {
        flags |= MA_SOUND_FLAG_NO_SPATIALIZATION;
    }
    auto *group = m_impl->getGroup(settings.bus);
#ifdef _WIN32
    const auto result = ma_sound_init_from_file_w(&m_impl->engine, path.c_str(), flags, group, nullptr, &voice->sound);
#else
    const auto result = ma_sound_init_from_file(&m_impl->engine, path.c_str(), flags, group, nullptr, &voice->sound);
#endif
    if (result != MA_SUCCESS) {
        return std::unexpected(result == MA_OUT_OF_MEMORY ? AudioError::AllocationFailed : AudioError::BackendFailure);
    }
    voice->initialized = true;
    applySettings(voice->sound, settings);
    auto handle = m_impl->voices.emplace(std::move(voice));
    if (!handle) {
        return std::unexpected(AudioError::AllocationFailed);
    }
    if (ma_sound_start(&(*m_impl->voices.get(*handle))->sound) != MA_SUCCESS) {
        m_impl->voices.erase(*handle);
        return std::unexpected(AudioError::BackendFailure);
    }
    return *handle;
}

std::expected<VoiceHandle, AudioError> AudioEngine::playMemory(std::span<const std::byte> encoded,
                                                               const VoiceSettings &settings) {
    if (!m_impl || encoded.empty() || !isSettingsValid(settings)) {
        return std::unexpected(AudioError::InvalidArgument);
    }
    auto voice = std::unique_ptr<detail::Voice>(new (std::nothrow) detail::Voice);
    if (!voice) {
        return std::unexpected(AudioError::AllocationFailed);
    }
    try {
        voice->encoded.assign(encoded.begin(), encoded.end());
    } catch (...) {
        return std::unexpected(AudioError::AllocationFailed);
    }
    auto decoder_config = ma_decoder_config_init_default();
    decoder_config.allocationCallbacks = {&m_impl->allocator, allocateAudio, reallocateAudio, freeAudio};
    if (ma_decoder_init_memory(voice->encoded.data(), voice->encoded.size(), &decoder_config, &voice->decoder) !=
        MA_SUCCESS) {
        return std::unexpected(AudioError::InvalidArgument);
    }
    voice->has_decoder = true;
    ma_uint32 flags = settings.stream ? 0U : static_cast<ma_uint32>(MA_SOUND_FLAG_DECODE);
    if (!settings.spatial) {
        flags |= MA_SOUND_FLAG_NO_SPATIALIZATION;
    }
    auto *group = m_impl->getGroup(settings.bus);
    if (ma_sound_init_from_data_source(&m_impl->engine, &voice->decoder, flags, group, &voice->sound) != MA_SUCCESS) {
        return std::unexpected(AudioError::BackendFailure);
    }
    voice->initialized = true;
    applySettings(voice->sound, settings);
    auto handle = m_impl->voices.emplace(std::move(voice));
    if (!handle) {
        return std::unexpected(AudioError::AllocationFailed);
    }
    if (ma_sound_start(&(*m_impl->voices.get(*handle))->sound) != MA_SUCCESS) {
        m_impl->voices.erase(*handle);
        return std::unexpected(AudioError::BackendFailure);
    }
    return *handle;
}

bool AudioEngine::stop(VoiceHandle handle) { return m_impl && m_impl->voices.erase(handle); }

bool AudioEngine::isPlaying(VoiceHandle handle) const {
    const auto *voice = m_impl ? m_impl->voices.get(handle) : nullptr;
    return voice != nullptr && ma_sound_is_playing(&(*voice)->sound);
}

bool AudioEngine::setPosition(VoiceHandle handle, math::Vec3 position) {
    auto *voice = m_impl ? m_impl->voices.get(handle) : nullptr;
    if (voice == nullptr || !isFinite(position)) {
        return false;
    }
    ma_sound_set_position(&(*voice)->sound, position.x, position.y, position.z);
    return true;
}

bool AudioEngine::setListener(math::Vec3 position, math::Vec3 forward, math::Vec3 up) {
    const float forward_length = math::length(forward);
    const float up_length = math::length(up);
    if (!m_impl || !isFinite(position) || !std::isfinite(forward_length) || !std::isfinite(up_length) ||
        forward_length <= 0.0F || up_length <= 0.0F) {
        return false;
    }
    forward = forward / forward_length;
    up = up / up_length;
    if (std::abs(math::dot(forward, up)) > 0.999F) {
        return false;
    }
    ma_engine_listener_set_position(&m_impl->engine, 0, position.x, position.y, position.z);
    ma_engine_listener_set_direction(&m_impl->engine, 0, forward.x, forward.y, forward.z);
    ma_engine_listener_set_world_up(&m_impl->engine, 0, up.x, up.y, up.z);
    return true;
}

bool AudioEngine::setBusGain(Bus bus, float gain) {
    if (!m_impl || static_cast<std::size_t>(bus) >= bus_count || !isGainValid(gain)) {
        return false;
    }
    if (bus == Bus::Master) {
        return ma_engine_set_volume(&m_impl->engine, gain) == MA_SUCCESS;
    }
    ma_sound_group_set_volume(m_impl->getGroup(bus), gain);
    return true;
}

void AudioEngine::collectFinished() {
    if (!m_impl) {
        return;
    }
    for (std::size_t index = m_impl->voices.getSize(); index > 0; --index) {
        const auto handle = m_impl->voices.getHandleAt(index - 1);
        if (ma_sound_at_end(&(*m_impl->voices.get(handle))->sound)) {
            m_impl->voices.erase(handle);
        }
    }
}

std::expected<std::size_t, AudioError> AudioEngine::mix(std::span<float> samples) {
    if (!m_impl || m_impl->output != OutputMode::Offline || samples.size() % channel_count != 0) {
        return std::unexpected(AudioError::InvalidArgument);
    }
    if (samples.empty()) {
        return 0;
    }
    ma_uint64 frames_read = 0;
    if (ma_engine_read_pcm_frames(&m_impl->engine, samples.data(), samples.size() / channel_count, &frames_read) !=
        MA_SUCCESS) {
        return std::unexpected(AudioError::BackendFailure);
    }
    return static_cast<std::size_t>(frames_read);
}

} // namespace star::audio
