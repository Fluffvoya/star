#pragma once

#include "asset/pak.hpp"
#include "platform/mapped_file.hpp"
#include "serialization/archive.hpp"

#include <array>
#include <cstring>
#include <optional>
#include <stdexcept>

namespace star::sample {

inline Guid sampleFileGuid(std::string_view name) {
    std::uint64_t hash = 14695981039346656037ULL;
    for (unsigned char byte : name) {
        hash = (hash ^ byte) * 1099511628211ULL;
    }
    std::array<std::uint8_t, 16> bytes{0x73, 0x74, 0x61, 0x72, 0x2d, 0x73, 0x61, 0x6d};
    for (unsigned i = 0; i < 8; ++i) {
        bytes[8 + i] = static_cast<std::uint8_t>(hash >> (i * 8));
    }
    return Guid::fromBytes(bytes);
}

class SampleContent {
  public:
    SampleContent(std::filesystem::path directory, std::string_view name) : m_directory(std::move(directory)) {
#if defined(STAR_SHIPPING)
        auto path = m_directory / "Content" / "Game.pak";
#if defined(__APPLE__)
        if (m_directory.filename() == "MacOS") {
            path = m_directory.parent_path() / "Resources" / "Game.pak";
        }
#endif
        if (!std::filesystem::exists(path)) {
            path = m_directory / "Content" / (std::string(name) + ".pak");
        }
        auto archive = PakArchive::open(path);
        if (!archive) {
            throw std::runtime_error("Cannot open sample Pak: " + path.string());
        }
        m_archive = std::move(*archive);
#else
        static_cast<void>(name);
#endif
    }

    [[nodiscard]] std::vector<std::byte> read(std::string_view name) const {
        if (m_archive) {
            auto bytes = m_archive->read(sampleFileGuid(name));
            if (bytes) {
                return std::move(*bytes);
            }
        } else if (auto source = MappedFile::open(m_directory / name)) {
            const auto bytes = source->getBytes();
            return {bytes.begin(), bytes.end()};
        }
        throw std::runtime_error("Cannot read sample asset: " + std::string(name));
    }

    [[nodiscard]] std::string text(std::string_view name) const {
        const auto bytes = read(name);
        return {reinterpret_cast<const char *>(bytes.data()), bytes.size()};
    }

    [[nodiscard]] serialization::ArchiveDocument document(std::string_view name) const {
        auto result = m_archive ? serialization::readBinary(read(name)) : serialization::readYaml(text(name));
        if (!result) {
            throw std::runtime_error("Invalid sample document: " + std::string(name) + result.error().path);
        }
        return std::move(*result);
    }

    [[nodiscard]] std::vector<std::uint32_t> shader(std::string_view name) const {
        const auto bytes = read(name);
        if (bytes.empty() || bytes.size() % sizeof(std::uint32_t) != 0) {
            throw std::runtime_error("Invalid shader asset: " + std::string(name));
        }
        std::vector<std::uint32_t> words(bytes.size() / sizeof(std::uint32_t));
        std::memcpy(words.data(), bytes.data(), bytes.size());
        return words;
    }

  private:
    std::filesystem::path m_directory;
    std::optional<PakArchive> m_archive;
};

} // namespace star::sample
