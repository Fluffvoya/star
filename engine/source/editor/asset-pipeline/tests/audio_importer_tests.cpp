#include "asset-pipeline/audio_importer.hpp"
#include "asset-pipeline/cached_audio_import.hpp"
#include "test_support.hpp"

#include <cstdint>
#include <filesystem>
#include <string_view>
#include <vector>

namespace {

using namespace star::asset_pipeline;

std::vector<std::byte> waveSource(std::uint16_t channels, std::uint32_t sample_rate) {
    std::vector<std::byte> bytes;
    const auto append = [&bytes](std::uint32_t value, int count) {
        for (int byte = 0; byte < count; ++byte) {
            bytes.push_back(std::byte((value >> (byte * 8)) & 0xffU));
        }
    };
    const auto tag = [&bytes](std::string_view text) {
        for (const char character : text) {
            bytes.push_back(std::byte(character));
        }
    };
    tag("RIFF");
    append(36 + 8, 4);
    tag("WAVEfmt ");
    append(16, 4);
    append(1, 2);
    append(channels, 2);
    append(sample_rate, 4);
    append(sample_rate * static_cast<std::uint32_t>(channels) * 2U, 4);
    append(static_cast<std::uint32_t>(channels) * 2U, 2);
    append(16, 2);
    tag("data");
    append(8, 4);
    for (int index = 0; index < 4; ++index) {
        append(0x2000, 2);
    }
    return bytes;
}

} // namespace

STAR_TEST(audio_importer_keeps_the_encoded_payload_and_rejects_unknown_containers) {
    const auto source = waveSource(2, 48'000);
    const auto imported = importAudioClip(source);
    STAR_CHECK(imported.has_value());
    STAR_CHECK(imported->format == star::AudioClipFormat::Wav);
    STAR_CHECK(imported->sample_rate == 48'000 && imported->channels == 2);
    STAR_CHECK(imported->encoded == source);

    const std::array junk{std::byte{'n'}, std::byte{'o'}, std::byte{'p'}, std::byte{'e'}};
    const auto unknown = importAudioClip(junk);
    STAR_CHECK(!unknown.has_value());
    STAR_CHECK(!unknown.error().message.empty());

    const auto empty = importAudioClip({});
    STAR_CHECK(!empty.has_value());
}

STAR_TEST(audio_importer_caches_by_source_meta_and_platform) {
    struct TemporaryCache {
        std::filesystem::path path = std::filesystem::temp_directory_path() / star::Guid::generate().toString();
        ~TemporaryCache() {
            std::error_code error;
            std::filesystem::remove_all(path, error);
        }
    } directory;
    const DerivedDataCache cache(directory.path);
    const auto source = waveSource(1, 22'050);
    auto meta = readAssetMeta(R"(
StarFile: Meta
Guid: 7f2e3d4c5b6a79881f2e3d4c5b6a7988
Importer: star::AudioImporter
ImporterVersion: 1
Settings: {}
)")
                    .value();

    const auto first = importCachedAudioClip(source, meta, "windows", cache);
    STAR_CHECK(first.has_value());
    STAR_CHECK(!first->cache_hit);
    STAR_CHECK(first->clip.encoded == source);

    const auto hit = importCachedAudioClip(source, meta, "windows", cache);
    STAR_CHECK(hit.has_value());
    STAR_CHECK(hit->cache_hit);
    STAR_CHECK(hit->clip == first->clip);
    const auto stored = cache.read(first->key).value().value();
    STAR_CHECK(star::readAudioClipAsset(stored).value() == first->clip);

    // A different platform and a newer importer version must both produce a fresh key.
    const auto other_platform = importCachedAudioClip(source, meta, "macos", cache);
    STAR_CHECK(other_platform.has_value());
    STAR_CHECK(!other_platform->cache_hit);
    STAR_CHECK(other_platform->key != first->key);

    meta.importer_version = audio_importer_version + 1;
    const auto stale = importCachedAudioClip(source, meta, "windows", cache);
    STAR_CHECK(!stale.has_value());
    STAR_CHECK(stale.error().code == CachedAudioErrorCode::InvalidMeta);

    meta.importer_version = audio_importer_version;
    meta.importer = "star::TextureImporter";
    const auto wrong_importer = importCachedAudioClip(source, meta, "windows", cache);
    STAR_CHECK(!wrong_importer.has_value());
    STAR_CHECK(wrong_importer.error().code == CachedAudioErrorCode::InvalidMeta);
}
