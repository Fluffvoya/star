#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

namespace star::skeletal_archive {

inline constexpr std::size_t max_size = 64U * 1024U * 1024U;
inline constexpr std::size_t header_size = 16;
inline constexpr std::array skeleton_tag{'S', 'S', 'K', '1'};
inline constexpr std::array clip_tag{'S', 'A', 'N', '1'};
inline constexpr std::array additive_tag{'S', 'A', 'D', '1'};

inline std::uint64_t checksum(std::span<const std::byte> payload, std::uint64_t hash = 14695981039346656037ULL) {
    for (const auto value : payload) {
        hash ^= std::to_integer<std::uint8_t>(value);
        hash *= 1099511628211ULL;
    }
    return hash;
}

template <typename T> void append(std::vector<std::byte> &out, T value) {
    for (std::size_t index = 0; index < sizeof(T); ++index) {
        out.push_back(static_cast<std::byte>((value >> (index * 8U)) & 255U));
    }
}

template <typename T> T read(std::span<const std::byte> bytes, std::size_t offset) {
    T result = 0;
    for (std::size_t index = 0; index < sizeof(T); ++index) {
        result |= static_cast<T>(std::to_integer<std::uint8_t>(bytes[offset + index])) << (index * 8U);
    }
    return result;
}

} // namespace star::skeletal_archive
