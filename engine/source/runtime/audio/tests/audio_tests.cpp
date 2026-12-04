#include "test_support.hpp"

#include "audio/audio_engine.hpp"
#include "core/guid.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <fstream>
#include <string_view>
#include <vector>

namespace {

using namespace star::audio;

constexpr std::uint32_t clip_frames = 4096;

class WaveFile {
  public:
    WaveFile() : path(std::filesystem::temp_directory_path() / (star::Guid::generate().toString() + ".wav")) {
        std::ofstream file(path, std::ios::binary);
        const auto writeNumber = [&file](std::uint32_t value, int bytes) {
            for (int byte = 0; byte < bytes; ++byte) {
                file.put(static_cast<char>((value >> (byte * 8)) & 0xff));
            }
        };
        file.write("RIFF", 4);
        writeNumber(36 + clip_frames * 2, 4);
        file.write("WAVEfmt ", 8);
        writeNumber(16, 4);
        writeNumber(1, 2);
        writeNumber(1, 2);
        writeNumber(AudioEngine::sample_rate, 4);
        writeNumber(AudioEngine::sample_rate * 2, 4);
        writeNumber(2, 2);
        writeNumber(16, 2);
        file.write("data", 4);
        writeNumber(clip_frames * 2, 4);
        for (std::uint32_t frame = 0; frame < clip_frames; ++frame) {
            writeNumber(frame % 96 < 48 ? 6144 : 65536 - 6144, 2);
        }
        file.close();
        STAR_CHECK(file.good());
    }

    ~WaveFile() {
        std::error_code error;
        std::filesystem::remove(path, error);
    }

    std::filesystem::path path;
};

float energy(std::span<const float> samples) {
    float sum = 0.0F;
    for (float sample : samples) {
        sum += std::abs(sample);
    }
    return sum;
}

STAR_TEST(audioMixesOneShotsAndReleasesFinishedHandles) {
    const WaveFile wave;
    auto engine = AudioEngine::create(OutputMode::Offline);
    STAR_CHECK(engine);
    STAR_CHECK(!engine->play(wave.path.parent_path() / "missing-star-audio-file.wav"));
    STAR_CHECK(!engine->play(wave.path, {.pitch = 0.0F, .position = {}}));
    auto voice = engine->play(wave.path);
    STAR_CHECK(voice && engine->isPlaying(*voice));
    std::vector<float> samples((clip_frames + 1024) * AudioEngine::channel_count);
    const auto mixed = engine->mix(samples);
    STAR_CHECK(mixed && *mixed == clip_frames + 1024);
    STAR_CHECK(energy(samples) > 1.0F);
    engine->collectFinished();
    STAR_CHECK(!engine->isPlaying(*voice) && !engine->stop(*voice));

    const auto next = engine->play(wave.path);
    STAR_CHECK(next && *next != *voice && engine->stop(*next));
    STAR_CHECK(!engine->mix(std::span(samples).first(1)));
}

STAR_TEST(audioStreamsLoopingFilesThroughTheirBus) {
    const WaveFile wave;
    auto engine = AudioEngine::create(OutputMode::Offline);
    STAR_CHECK(engine);
    const auto voice = engine->play(wave.path, {.bus = Bus::Music, .loop = true, .stream = true, .position = {}});
    STAR_CHECK(voice);
    std::array<float, 512> samples{};
    STAR_CHECK(engine->mix(samples));
    STAR_CHECK(energy(samples) > 1.0F);
    STAR_CHECK(engine->setBusGain(Bus::Music, 0.0F));
    STAR_CHECK(engine->mix(samples));
    STAR_CHECK(energy(samples) < 0.0001F);
    engine->collectFinished();
    STAR_CHECK(engine->isPlaying(*voice) && engine->stop(*voice));
    STAR_CHECK(engine->mix(samples));
    STAR_CHECK(energy(samples) < 0.0001F);
}

STAR_TEST(audioSpatializesRelativeToTheActiveListener) {
    const WaveFile wave;
    auto engine = AudioEngine::create(OutputMode::Offline);
    STAR_CHECK(engine);
    STAR_CHECK(engine->setListener({}, {0.0F, 0.0F, -1.0F}, {0.0F, 1.0F, 0.0F}));
    STAR_CHECK(!engine->setListener({}, {0.0F, 1.0F, 0.0F}, {0.0F, 1.0F, 0.0F}));
    const auto voice = engine->play(wave.path, {.loop = true, .spatial = true, .position = {3.0F, 0.0F, -1.0F}});
    STAR_CHECK(voice);
    std::array<float, 4096> samples{};
    const auto difference = [&samples] {
        float balance = 0.0F;
        for (std::size_t index = 0; index < samples.size(); index += 2) {
            balance += std::abs(samples[index + 1]) - std::abs(samples[index]);
        }
        return balance;
    };
    STAR_CHECK(engine->mix(samples));
    STAR_CHECK(difference() > 1.0F);
    STAR_CHECK(engine->setPosition(*voice, {-3.0F, 0.0F, -1.0F}));
    STAR_CHECK(engine->mix(samples));
    STAR_CHECK(difference() < -1.0F);
}

STAR_TEST(audioPlaysEncodedMemoryWithoutAFile) {
    std::vector<std::byte> encoded;
    const auto append = [&encoded](std::uint32_t value, int bytes) {
        for (int byte = 0; byte < bytes; ++byte) {
            encoded.push_back(std::byte((value >> (byte * 8)) & 0xffU));
        }
    };
    const auto tag = [&encoded](std::string_view text) {
        for (const char character : text) {
            encoded.push_back(std::byte(character));
        }
    };
    tag("RIFF");
    append(36 + clip_frames * 2, 4);
    tag("WAVEfmt ");
    append(16, 4);
    append(1, 2);
    append(1, 2);
    append(AudioEngine::sample_rate, 4);
    append(AudioEngine::sample_rate * 2, 4);
    append(2, 2);
    append(16, 2);
    tag("data");
    append(clip_frames * 2, 4);
    for (std::uint32_t frame = 0; frame < clip_frames; ++frame) {
        append(frame % 96 < 48 ? 6144 : 65536 - 6144, 2);
    }

    auto engine = AudioEngine::create(OutputMode::Offline);
    STAR_CHECK(engine);
    STAR_CHECK(!engine->playMemory({}));
    const auto voice = engine->playMemory(encoded);
    STAR_CHECK(voice && engine->isPlaying(*voice));

    std::vector<float> samples((clip_frames + 1024) * AudioEngine::channel_count);
    const auto mixed = engine->mix(samples);
    STAR_CHECK(mixed && *mixed == clip_frames + 1024);
    STAR_CHECK(energy(samples) > 1.0F);

    engine->collectFinished();
    STAR_CHECK(!engine->isPlaying(*voice) && !engine->stop(*voice));

    // The engine owns its copy, so releasing the caller buffer must not disturb a new voice.
    encoded.clear();
    const auto repeated = engine->playMemory(encoded);
    STAR_CHECK(!repeated);
}

STAR_TEST(audioStartsDefaultPlaybackOrReportsMissingDevice) {
    auto engine = AudioEngine::create();
    if (engine) {
        std::cout << "Default audio device started\n";
        std::array<float, 2> samples{};
        STAR_CHECK(!engine->mix(samples));
    } else {
        std::cout << "Default audio device unavailable\n";
        STAR_CHECK(engine.error() == AudioError::DeviceUnavailable);
    }
}

} // namespace
