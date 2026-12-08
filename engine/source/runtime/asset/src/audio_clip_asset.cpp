#include "asset/audio_clip_asset.hpp"

#include "asset_binary.hpp"

#include <algorithm>
#include <array>
#include <optional>
#include <string_view>
#include <utility>

namespace star {
namespace {

constexpr std::array magic{std::byte{'S'}, std::byte{'T'}, std::byte{'A'}, std::byte{'U'}};
constexpr std::uint32_t version = 1;

using asset_binary::appendUInt32;
using asset_binary::takeUInt32;

std::uint16_t readUInt16(std::span<const std::byte> bytes, std::size_t offset) {
    return static_cast<std::uint16_t>(std::to_integer<std::uint16_t>(bytes[offset]) |
                                      (std::to_integer<std::uint16_t>(bytes[offset + 1]) << 8));
}

std::uint32_t readUInt32(std::span<const std::byte> bytes, std::size_t offset) {
    std::uint32_t value = 0;
    for (unsigned index = 0; index < 4; ++index) {
        value |= std::to_integer<std::uint32_t>(bytes[offset + index]) << (8 * index);
    }
    return value;
}

bool hasTag(std::span<const std::byte> bytes, std::size_t offset, std::string_view tag) {
    if (bytes.size() < offset + tag.size()) {
        return false;
    }
    for (std::size_t index = 0; index < tag.size(); ++index) {
        if (std::to_integer<char>(bytes[offset + index]) != tag[index]) {
            return false;
        }
    }
    return true;
}

// Walks the RIFF chunk list for the fmt chunk. Chunk sizes are little endian and odd sizes are padded.
std::optional<std::pair<std::uint32_t, std::uint32_t>> parseWaveFormat(std::span<const std::byte> bytes) {
    std::size_t offset = 12;
    while (offset + 8 <= bytes.size()) {
        const auto size = readUInt32(bytes, offset + 4);
        const auto payload = offset + 8;
        if (hasTag(bytes, offset, "fmt ") && payload + 16 <= bytes.size()) {
            const auto channels = readUInt16(bytes, payload + 2);
            const auto sample_rate = readUInt32(bytes, payload + 4);
            return std::pair{sample_rate, std::uint32_t{channels}};
        }
        const std::size_t advance = std::size_t{8} + size + (size & 1U);
        if (advance < 8 || offset + advance > bytes.size()) {
            return std::nullopt;
        }
        offset += advance;
    }
    return std::nullopt;
}

// The first Ogg page carries the codec identification packet. Vorbis and Opus place the fields at
// different offsets, so both layouts are probed.
std::optional<std::pair<std::uint32_t, std::uint32_t>> parseOggFormat(std::span<const std::byte> bytes) {
    if (bytes.size() < 28 || std::to_integer<std::uint8_t>(bytes[4]) != 0) {
        return std::nullopt;
    }
    const auto segments = std::to_integer<std::size_t>(bytes[26]);
    const auto payload = std::size_t{27} + segments;
    if (payload >= bytes.size()) {
        return std::nullopt;
    }
    if (hasTag(bytes, payload, "\x01vorbis") && payload + 16 <= bytes.size()) {
        const auto channels = std::uint32_t{std::to_integer<std::uint8_t>(bytes[payload + 11])};
        return std::pair{readUInt32(bytes, payload + 12), channels};
    }
    if (hasTag(bytes, payload, "OpusHead") && payload + 19 <= bytes.size()) {
        const auto channels = std::uint32_t{std::to_integer<std::uint8_t>(bytes[payload + 9])};
        // Opus always decodes at 48 kHz; the header field is only the original input rate.
        return std::pair{std::uint32_t{48'000}, channels};
    }
    return std::nullopt;
}

// STREAMINFO packs a 20-bit sample rate and a 3-bit channel count minus one into eight bytes.
std::optional<std::pair<std::uint32_t, std::uint32_t>> parseFlacFormat(std::span<const std::byte> bytes) {
    constexpr std::size_t stream_info = 8;
    if (bytes.size() < stream_info + 18) {
        return std::nullopt;
    }
    const auto packed = stream_info + 10;
    const auto first = std::to_integer<std::uint32_t>(bytes[packed]);
    const auto second = std::to_integer<std::uint32_t>(bytes[packed + 1]);
    const auto third = std::to_integer<std::uint32_t>(bytes[packed + 2]);
    const auto sample_rate = (first << 12) | (second << 4) | (third >> 4);
    const auto channels = ((third >> 1) & 0x07U) + 1;
    return std::pair{sample_rate, channels};
}

constexpr std::array<std::uint32_t, 3> mpeg1_rates{44'100, 48'000, 32'000};
constexpr std::array<std::uint32_t, 3> mpeg2_rates{22'050, 24'000, 16'000};

// Skips an ID3v2 tag and reads the first frame header that follows it.
std::optional<std::pair<std::uint32_t, std::uint32_t>> parseMp3Format(std::span<const std::byte> bytes) {
    std::size_t offset = 0;
    if (hasTag(bytes, 0, "ID3") && bytes.size() >= 10) {
        const auto size = (std::to_integer<std::size_t>(bytes[6]) << 21) |
                          (std::to_integer<std::size_t>(bytes[7]) << 14) |
                          (std::to_integer<std::size_t>(bytes[8]) << 7) | std::to_integer<std::size_t>(bytes[9]);
        offset = 10 + size;
    }
    for (; offset + 4 <= bytes.size(); ++offset) {
        if (std::to_integer<std::uint8_t>(bytes[offset]) != 0xFF ||
            (std::to_integer<std::uint8_t>(bytes[offset + 1]) & 0xE0U) != 0xE0U) {
            continue;
        }
        const auto second = std::to_integer<std::uint8_t>(bytes[offset + 1]);
        const auto third = std::to_integer<std::uint8_t>(bytes[offset + 2]);
        const auto fourth = std::to_integer<std::uint8_t>(bytes[offset + 3]);
        const auto version_bits = (second >> 3) & 0x03U;
        const auto rate_index = (third >> 2) & 0x03U;
        if (version_bits == 1 || rate_index == 3 || ((third >> 4) & 0x0FU) == 0x0FU) {
            continue;
        }
        const bool mpeg1 = version_bits == 3;
        const auto table = mpeg1 ? mpeg1_rates : mpeg2_rates;
        const auto sample_rate = mpeg1 ? table[rate_index] : table[rate_index] / (version_bits == 2 ? 2 : 4);
        const auto channels = (fourth >> 6) == 3 ? 1U : 2U;
        return std::pair{sample_rate, channels};
    }
    return std::nullopt;
}

} // namespace

std::expected<AudioClipAsset, AudioClipAssetError> readAudioClipSource(std::span<const std::byte> bytes) {
    if (bytes.empty()) {
        return std::unexpected(AudioClipAssetError::EmptyPayload);
    }
    AudioClipAsset clip;
    std::optional<std::pair<std::uint32_t, std::uint32_t>> metadata;
    if (hasTag(bytes, 0, "RIFF") && hasTag(bytes, 8, "WAVE")) {
        clip.format = AudioClipFormat::Wav;
        metadata = parseWaveFormat(bytes);
    } else if (hasTag(bytes, 0, "OggS")) {
        clip.format = AudioClipFormat::Ogg;
        metadata = parseOggFormat(bytes);
    } else if (hasTag(bytes, 0, "fLaC")) {
        clip.format = AudioClipFormat::Flac;
        metadata = parseFlacFormat(bytes);
    } else if (hasTag(bytes, 0, "ID3") || (std::to_integer<std::uint8_t>(bytes[0]) == 0xFF && bytes.size() > 1 &&
                                           (std::to_integer<std::uint8_t>(bytes[1]) & 0xE0U) == 0xE0U)) {
        clip.format = AudioClipFormat::Mp3;
        metadata = parseMp3Format(bytes);
    }
    if (metadata) {
        clip.sample_rate = metadata->first;
        clip.channels = metadata->second;
    }
    clip.encoded.assign(bytes.begin(), bytes.end());
    return clip;
}

std::expected<std::vector<std::byte>, AudioClipAssetError> writeAudioClipAsset(const AudioClipAsset &clip) {
    const auto format = static_cast<std::uint32_t>(clip.format);
    if (format > static_cast<std::uint32_t>(AudioClipFormat::Mp3)) {
        return std::unexpected(AudioClipAssetError::InvalidHeader);
    }
    if (clip.encoded.empty()) {
        return std::unexpected(AudioClipAssetError::EmptyPayload);
    }
    std::vector<std::byte> bytes(magic.begin(), magic.end());
    appendUInt32(bytes, version);
    appendUInt32(bytes, format);
    appendUInt32(bytes, clip.sample_rate);
    appendUInt32(bytes, clip.channels);
    appendUInt32(bytes, static_cast<std::uint32_t>(clip.encoded.size()));
    bytes.insert(bytes.end(), clip.encoded.begin(), clip.encoded.end());
    return bytes;
}

std::expected<AudioClipAsset, AudioClipAssetError> readAudioClipAsset(std::span<const std::byte> bytes) {
    if (bytes.size() < magic.size() || !std::ranges::equal(bytes.first(magic.size()), magic)) {
        return std::unexpected(AudioClipAssetError::InvalidHeader);
    }
    bytes = bytes.subspan(magic.size());
    const auto file_version = takeUInt32(bytes);
    const auto format = takeUInt32(bytes);
    const auto sample_rate = takeUInt32(bytes);
    const auto channels = takeUInt32(bytes);
    const auto payload_size = takeUInt32(bytes);
    if (!file_version || !format || !sample_rate || !channels || !payload_size) {
        return std::unexpected(AudioClipAssetError::TruncatedPayload);
    }
    if (*file_version != version) {
        return std::unexpected(AudioClipAssetError::UnsupportedVersion);
    }
    if (*format > static_cast<std::uint32_t>(AudioClipFormat::Mp3)) {
        return std::unexpected(AudioClipAssetError::InvalidHeader);
    }
    if (*payload_size == 0) {
        return std::unexpected(AudioClipAssetError::EmptyPayload);
    }
    const auto size = static_cast<std::size_t>(*payload_size);
    if (size > bytes.size()) {
        return std::unexpected(AudioClipAssetError::TruncatedPayload);
    }
    AudioClipAsset clip{static_cast<AudioClipFormat>(*format), *sample_rate, *channels,
                        std::vector<std::byte>(bytes.begin(), bytes.begin() + static_cast<std::ptrdiff_t>(size))};
    return clip;
}

} // namespace star
