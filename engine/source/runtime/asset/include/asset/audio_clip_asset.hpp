#pragma once

#include "asset/export.hpp"

#include <cstddef>
#include <cstdint>
#include <expected>
#include <span>
#include <vector>

namespace star {

// Source container of the encoded payload. Unknown covers files whose header could not be read.
enum class AudioClipFormat : std::uint8_t { Unknown, Wav, Ogg, Flac, Mp3 };

// A clip keeps the encoded container bytes. Decoding happens at playback time through miniaudio,
// so the cooked payload is the original file and no encoder is required by the asset pipeline.
struct AudioClipAsset {
    AudioClipFormat format = AudioClipFormat::Unknown;
    // Zero when the source header did not expose the field.
    std::uint32_t sample_rate = 0;
    std::uint32_t channels = 0;
    std::vector<std::byte> encoded;

    friend bool operator==(const AudioClipAsset &, const AudioClipAsset &) = default;
};

enum class AudioClipAssetError : std::uint8_t {
    InvalidHeader,
    UnsupportedVersion,
    EmptyPayload,
    TruncatedPayload,
};

// Reads the container header and keeps the payload. Metadata that cannot be read stays zero.
[[nodiscard]] STAR_ASSET_API std::expected<AudioClipAsset, AudioClipAssetError>
readAudioClipSource(std::span<const std::byte> bytes);

// Cooked binary form: "STAU" magic, version, format, sample rate, channels, then the payload.
[[nodiscard]] STAR_ASSET_API std::expected<std::vector<std::byte>, AudioClipAssetError>
writeAudioClipAsset(const AudioClipAsset &clip);

[[nodiscard]] STAR_ASSET_API std::expected<AudioClipAsset, AudioClipAssetError>
readAudioClipAsset(std::span<const std::byte> bytes);

} // namespace star
