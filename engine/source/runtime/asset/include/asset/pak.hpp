#pragma once

#include "asset/export.hpp"
#include "core/guid.hpp"

#include <cstddef>
#include <cstdint>
#include <expected>
#include <filesystem>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace star {

enum class PakCompression : std::uint32_t { Stored, Zstd, Lz4 };

enum class PakError : std::uint8_t {
    InvalidInput,
    UnsupportedVersion,
    UnsupportedFlags,
    InvalidArchive,
    IoFailed,
    AssetNotFound,
    RangeOutsideAsset,
    CompressionFailed,
    IntegrityMismatch,
    AllocationFailed,
    PatchRemovesAssets,
};

struct PakInputAsset {
    Guid guid;
    std::string_view type;
    std::span<const std::byte> bytes;
    std::span<const Guid> dependencies;
    PakCompression compression = PakCompression::Zstd;
};

struct PakAssetInfo {
    Guid guid;
    std::string type;
    std::uint64_t size;
    std::uint64_t content_hash;
    std::vector<Guid> dependencies;
};

struct PakGameVersion {
    std::uint16_t major;
    std::uint16_t minor;
    std::uint16_t patch;
    friend bool operator==(const PakGameVersion &, const PakGameVersion &) = default;
};

[[nodiscard]] STAR_ASSET_API std::optional<PakGameVersion> parsePakGameVersion(std::string_view text) noexcept;

// Sorts assets and dependencies by GUID. Each block is at most 256 KiB uncompressed.
[[nodiscard]] STAR_ASSET_API std::expected<std::vector<std::byte>, PakError>
writePak(std::span<const PakInputAsset> assets, std::optional<PakGameVersion> game_version = std::nullopt);

// The file and its mapped contents must remain stable while any PakArchive copy is alive.
class STAR_ASSET_API PakArchive final {
  public:
    [[nodiscard]] static std::expected<PakArchive, PakError> open(const std::filesystem::path &path);

    [[nodiscard]] std::optional<PakGameVersion> getGameVersion() const noexcept;
    [[nodiscard]] const PakAssetInfo *find(Guid guid) const noexcept;
    [[nodiscard]] std::expected<std::vector<std::byte>, PakError> read(Guid guid) const;
    [[nodiscard]] std::expected<std::vector<std::byte>, PakError> read(Guid guid, std::uint64_t offset,
                                                                       std::size_t count) const;
    // Creates a partial archive of new and changed assets. Removing assets requires a new base archive.
    [[nodiscard]] std::expected<std::vector<std::byte>, PakError> buildPatchFrom(const PakArchive &base) const;

  private:
    struct Impl;
    explicit PakArchive(std::shared_ptr<const Impl> impl) noexcept;
    std::shared_ptr<const Impl> m_impl;
};

// Mount base archives first and patches or DLC last. Reads select the highest-priority asset.
class STAR_ASSET_API PakMounts final {
  public:
    [[nodiscard]] std::expected<void, PakError> mount(PakArchive archive);
    [[nodiscard]] const PakAssetInfo *find(Guid guid) const noexcept;
    [[nodiscard]] std::expected<std::vector<std::byte>, PakError> read(Guid guid) const;

  private:
    friend class AssetManager;
    [[nodiscard]] const PakArchive *findArchive(Guid guid) const noexcept;
    std::vector<PakArchive> m_archives;
};

} // namespace star
