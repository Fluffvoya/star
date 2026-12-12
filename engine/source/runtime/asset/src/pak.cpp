#include "asset/pak.hpp"

#include "asset_binary.hpp"
#include "platform/mapped_file.hpp"

#include <lz4.h>
#include <xxhash.h>
#include <zstd.h>

#include <algorithm>
#include <array>
#include <charconv>
#include <limits>
#include <map>
#include <new>
#include <optional>
#include <stdexcept>
#include <utility>

namespace star {
namespace {

using Bytes = std::span<const std::byte>;
using Buffer = std::vector<std::byte>;
using asset_binary::appendUInt32;
using asset_binary::takeUInt32;

constexpr std::array magic{std::byte{'S'}, std::byte{'T'}, std::byte{'A'}, std::byte{'R'},
                           std::byte{'P'}, std::byte{'A'}, std::byte{'K'}, std::byte{0}};
constexpr std::size_t header_size = 32;
constexpr std::size_t versioned_header_size = header_size + 12;
constexpr std::size_t block_size = 256 * 1024;
constexpr std::uint32_t version = 1;
constexpr std::uint32_t version_with_game_version = 2;

struct Block {
    std::uint64_t offset;
    std::uint32_t stored_size;
    std::uint32_t size;
    PakCompression compression;
    std::uint64_t hash;
};

struct Entry {
    PakAssetInfo info;
    std::vector<Block> blocks;
};

void appendUInt64(Buffer &output, std::uint64_t value) {
    appendUInt32(output, static_cast<std::uint32_t>(value));
    appendUInt32(output, static_cast<std::uint32_t>(value >> 32));
}

std::optional<std::uint64_t> takeUInt64(Bytes &bytes) {
    if (bytes.size() < 8) {
        return {};
    }
    const auto low = *takeUInt32(bytes);
    const auto high = *takeUInt32(bytes);
    return (static_cast<std::uint64_t>(high) << 32) | low;
}

void appendGuid(Buffer &output, Guid guid) {
    const auto bytes = std::as_bytes(std::span(guid.getBytes()));
    output.insert(output.end(), bytes.begin(), bytes.end());
}

std::optional<Guid> takeGuid(Bytes &bytes) {
    std::array<std::uint8_t, 16> value{};
    if (bytes.size() < value.size()) {
        return {};
    }
    std::ranges::transform(bytes.first(value.size()), value.begin(),
                           [](auto byte) { return std::to_integer<std::uint8_t>(byte); });
    bytes = bytes.subspan(value.size());
    const auto guid = Guid::fromBytes(value);
    return guid.isValid() ? std::optional(guid) : std::nullopt;
}

std::uint64_t hashBytes(Bytes bytes) { return XXH64(bytes.data(), bytes.size(), 0); }

bool validType(std::string_view type) {
    return !type.empty() && type.size() <= 255 && std::ranges::all_of(type, [](char c) {
        return (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == ':' || c == '_';
    });
}

void appendBlock(Buffer &toc, const Block &block) {
    appendUInt64(toc, block.offset);
    appendUInt32(toc, block.stored_size);
    appendUInt32(toc, block.size);
    appendUInt32(toc, static_cast<std::uint32_t>(block.compression));
    appendUInt64(toc, block.hash);
}

std::optional<Block> takeBlock(Bytes &toc, std::uint64_t data_cursor, std::uint64_t data_end, std::uint64_t remaining) {
    const auto offset = takeUInt64(toc);
    const auto stored = takeUInt32(toc);
    const auto size = takeUInt32(toc);
    const auto codec = takeUInt32(toc);
    const auto hash = takeUInt64(toc);
    if (!offset || *offset != data_cursor || !stored || *stored == 0 || *stored > data_end - data_cursor || !size ||
        *size != std::min<std::uint64_t>(remaining, block_size) || *stored > *size || !codec || !hash ||
        *codec > static_cast<std::uint32_t>(PakCompression::Lz4) ||
        ((*codec == static_cast<std::uint32_t>(PakCompression::Stored)) != (*stored == *size))) {
        return {};
    }
    return Block{*offset, *stored, *size, static_cast<PakCompression>(*codec), *hash};
}

std::expected<Block, PakError> compressBlock(Buffer &output, Bytes raw, PakCompression compression) {
    Buffer compressed;
    if (compression == PakCompression::Zstd) {
        compressed.resize(ZSTD_compressBound(raw.size()));
        const auto written = ZSTD_compress(compressed.data(), compressed.size(), raw.data(), raw.size(), 3);
        if (ZSTD_isError(written) != 0) {
            return std::unexpected(PakError::CompressionFailed);
        }
        compressed.resize(written);
    } else if (compression == PakCompression::Lz4) {
        const auto size = static_cast<int>(raw.size());
        const auto capacity = LZ4_compressBound(size);
        compressed.resize(static_cast<std::size_t>(capacity));
        const auto written = LZ4_compress_default(reinterpret_cast<const char *>(raw.data()),
                                                  reinterpret_cast<char *>(compressed.data()), size, capacity);
        if (written <= 0) {
            return std::unexpected(PakError::CompressionFailed);
        }
        compressed.resize(static_cast<std::size_t>(written));
    }
    const bool store = compressed.empty() || compressed.size() >= raw.size();
    const Bytes bytes = store ? raw : Bytes(compressed);
    const Block block{output.size(), static_cast<std::uint32_t>(bytes.size()), static_cast<std::uint32_t>(raw.size()),
                      store ? PakCompression::Stored : compression, hashBytes(raw)};
    output.insert(output.end(), bytes.begin(), bytes.end());
    return block;
}

std::expected<Bytes, PakError> unpackBlock(Bytes file, const Block &block, Buffer &scratch) {
    const auto input = file.subspan(static_cast<std::size_t>(block.offset), block.stored_size);
    Bytes decoded = input;
    if (block.compression != PakCompression::Stored) {
        scratch.resize(block.size);
        if (block.compression == PakCompression::Zstd) {
            const auto size = ZSTD_decompress(scratch.data(), scratch.size(), input.data(), input.size());
            if (ZSTD_isError(size) != 0 || size != scratch.size()) {
                return std::unexpected(PakError::CompressionFailed);
            }
        } else {
            const auto size = LZ4_decompress_safe(reinterpret_cast<const char *>(input.data()),
                                                  reinterpret_cast<char *>(scratch.data()),
                                                  static_cast<int>(input.size()), static_cast<int>(scratch.size()));
            if (size != static_cast<int>(scratch.size())) {
                return std::unexpected(PakError::CompressionFailed);
            }
        }
        decoded = scratch;
    }
    if (hashBytes(decoded) != block.hash) {
        return std::unexpected(PakError::IntegrityMismatch);
    }
    return decoded;
}

std::optional<Entry> takeEntry(Bytes &toc, std::uint64_t &data_cursor, std::uint64_t data_end) {
    const auto guid = takeGuid(toc);
    const auto type_size = takeUInt32(toc);
    if (!guid || !type_size || *type_size > toc.size()) {
        return {};
    }
    const std::string_view type{reinterpret_cast<const char *>(toc.data()), *type_size};
    toc = toc.subspan(*type_size);
    const auto size = takeUInt64(toc);
    const auto hash = takeUInt64(toc);
    const auto dependency_count = takeUInt32(toc);
    if (!validType(type) || !size || !hash || !dependency_count || *dependency_count > toc.size() / 16) {
        return {};
    }
    Entry entry{{*guid, std::string(type), *size, *hash, {}}, {}};
    entry.info.dependencies.reserve(*dependency_count);
    for (std::uint32_t i = 0; i < *dependency_count; ++i) {
        const auto dependency = takeGuid(toc);
        if (!dependency || (!entry.info.dependencies.empty() && *dependency <= entry.info.dependencies.back())) {
            return {};
        }
        entry.info.dependencies.push_back(*dependency);
    }
    const auto block_count = takeUInt32(toc);
    const auto expected_blocks = *size / block_size + (*size % block_size != 0);
    if (!block_count || *block_count != expected_blocks || *block_count > toc.size() / 28) {
        return {};
    }
    entry.blocks.reserve(*block_count);
    std::uint64_t remaining = *size;
    for (std::uint32_t i = 0; i < *block_count; ++i) {
        const auto block = takeBlock(toc, data_cursor, data_end, remaining);
        if (!block) {
            return {};
        }
        data_cursor += block->stored_size;
        remaining -= block->size;
        entry.blocks.push_back(*block);
    }
    return entry;
}

} // namespace

std::optional<PakGameVersion> parsePakGameVersion(std::string_view text) noexcept {
    PakGameVersion parsed{};
    for (auto *part : {&parsed.major, &parsed.minor, &parsed.patch}) {
        const auto separator = text.find('.');
        const auto token = text.substr(0, separator);
        if (token.empty() || (token.size() > 1 && token.front() == '0') ||
            ((separator == std::string_view::npos) != (part == &parsed.patch))) {
            return std::nullopt;
        }
        const auto [end, error] = std::from_chars(token.data(), token.data() + token.size(), *part);
        if (error != std::errc{} || end != token.data() + token.size()) {
            return std::nullopt;
        }
        text.remove_prefix(token.size() + (separator != std::string_view::npos ? 1 : 0));
    }
    return parsed;
}

std::expected<Buffer, PakError> writePak(std::span<const PakInputAsset> assets,
                                         std::optional<PakGameVersion> game_version) try {
    if (assets.size() > UINT32_MAX) {
        return std::unexpected(PakError::InvalidInput);
    }
    std::vector<const PakInputAsset *> sorted;
    sorted.reserve(assets.size());
    for (const auto &asset : assets) {
        if (!asset.guid.isValid() || !validType(asset.type) || asset.dependencies.size() > UINT32_MAX ||
            asset.compression > PakCompression::Lz4) {
            return std::unexpected(PakError::InvalidInput);
        }
        sorted.push_back(&asset);
    }
    std::ranges::sort(sorted, {}, [](const auto *asset) { return asset->guid; });
    Buffer output(game_version ? versioned_header_size : header_size);
    Buffer toc;
    appendUInt32(toc, static_cast<std::uint32_t>(sorted.size()));
    Guid previous;
    for (const auto *asset : sorted) {
        if (asset->guid == previous) {
            return std::unexpected(PakError::InvalidInput);
        }
        previous = asset->guid;
        appendGuid(toc, asset->guid);
        appendUInt32(toc, static_cast<std::uint32_t>(asset->type.size()));
        const auto type = std::as_bytes(std::span(asset->type));
        toc.insert(toc.end(), type.begin(), type.end());
        appendUInt64(toc, asset->bytes.size());
        appendUInt64(toc, hashBytes(asset->bytes));
        std::vector<Guid> dependencies(asset->dependencies.begin(), asset->dependencies.end());
        std::ranges::sort(dependencies);
        if (!dependencies.empty() && !dependencies.front().isValid()) {
            return std::unexpected(PakError::InvalidInput);
        }
        const auto duplicates = std::ranges::unique(dependencies);
        dependencies.erase(duplicates.begin(), duplicates.end());
        appendUInt32(toc, static_cast<std::uint32_t>(dependencies.size()));
        for (const auto dependency : dependencies) {
            appendGuid(toc, dependency);
        }

        const auto count = asset->bytes.size() / block_size + (asset->bytes.size() % block_size != 0);
        if (count > UINT32_MAX) {
            return std::unexpected(PakError::InvalidInput);
        }
        appendUInt32(toc, static_cast<std::uint32_t>(count));
        for (auto remaining = asset->bytes; !remaining.empty();) {
            const auto bytes = remaining.first(std::min(remaining.size(), block_size));
            const auto block = compressBlock(output, bytes, asset->compression);
            if (!block) {
                return std::unexpected(block.error());
            }
            appendBlock(toc, *block);
            remaining = remaining.subspan(bytes.size());
        }
    }
    Buffer header(magic.begin(), magic.end());
    appendUInt32(header, game_version ? version_with_game_version : version);
    appendUInt32(header, 0);
    appendUInt64(header, output.size());
    appendUInt64(header, toc.size());
    if (game_version) {
        appendUInt32(header, game_version->major);
        appendUInt32(header, game_version->minor);
        appendUInt32(header, game_version->patch);
    }
    std::ranges::copy(header, output.begin());
    output.insert(output.end(), toc.begin(), toc.end());
    return output;
} catch (const std::bad_alloc &) {
    return std::unexpected(PakError::AllocationFailed);
} catch (const std::length_error &) {
    return std::unexpected(PakError::AllocationFailed);
}

struct PakArchive::Impl {
    MappedFile file;
    std::map<Guid, Entry> entries;
    std::optional<PakGameVersion> game_version;
};

PakArchive::PakArchive(std::shared_ptr<const Impl> impl) noexcept : m_impl(std::move(impl)) {}

std::expected<PakArchive, PakError> PakArchive::open(const std::filesystem::path &path) try {
    auto mapped = MappedFile::open(path);
    if (!mapped) {
        return std::unexpected(PakError::IoFailed);
    }
    const auto file = mapped->getBytes();
    if (file.size() < header_size || !std::ranges::equal(file.first(magic.size()), magic)) {
        return std::unexpected(PakError::InvalidArchive);
    }
    auto header = file.subspan(magic.size(), header_size - magic.size());
    const auto format_version = *takeUInt32(header);
    if (format_version != version && format_version != version_with_game_version) {
        return std::unexpected(PakError::UnsupportedVersion);
    }
    if (takeUInt32(header) != 0) {
        return std::unexpected(PakError::UnsupportedFlags);
    }
    const auto toc_offset = *takeUInt64(header);
    const auto toc_size = *takeUInt64(header);
    const auto data_start = format_version == version ? header_size : versioned_header_size;
    if (toc_offset < data_start || toc_offset > file.size() || toc_size != file.size() - toc_offset) {
        return std::unexpected(PakError::InvalidArchive);
    }
    auto toc = file.subspan(static_cast<std::size_t>(toc_offset));
    const auto count = takeUInt32(toc);
    if (!count || *count > toc.size() / 45) {
        return std::unexpected(PakError::InvalidArchive);
    }
    std::optional<PakGameVersion> game_version;
    if (format_version == version_with_game_version) {
        auto fields = file.subspan(header_size, versioned_header_size - header_size);
        const auto major = *takeUInt32(fields);
        const auto minor = *takeUInt32(fields);
        const auto patch = *takeUInt32(fields);
        if (major > UINT16_MAX || minor > UINT16_MAX || patch > UINT16_MAX) {
            return std::unexpected(PakError::InvalidArchive);
        }
        game_version = PakGameVersion{static_cast<std::uint16_t>(major), static_cast<std::uint16_t>(minor),
                                      static_cast<std::uint16_t>(patch)};
    }
    auto impl = std::make_shared<Impl>(Impl{std::move(*mapped), {}, game_version});
    std::uint64_t data_cursor = data_start;
    Guid previous;
    for (std::uint32_t i = 0; i < *count; ++i) {
        auto entry = takeEntry(toc, data_cursor, toc_offset);
        if (!entry || entry->info.guid <= previous) {
            return std::unexpected(PakError::InvalidArchive);
        }
        previous = entry->info.guid;
        impl->entries.emplace(previous, std::move(*entry));
    }
    if (!toc.empty() || data_cursor != toc_offset) {
        return std::unexpected(PakError::InvalidArchive);
    }
    return PakArchive(std::move(impl));
} catch (const std::bad_alloc &) {
    return std::unexpected(PakError::AllocationFailed);
} catch (const std::length_error &) {
    return std::unexpected(PakError::AllocationFailed);
}

std::optional<PakGameVersion> PakArchive::getGameVersion() const noexcept {
    return m_impl ? m_impl->game_version : std::nullopt;
}

const PakAssetInfo *PakArchive::find(Guid guid) const noexcept {
    if (!m_impl) {
        return nullptr;
    }
    const auto found = m_impl->entries.find(guid);
    return found == m_impl->entries.end() ? nullptr : &found->second.info;
}

std::expected<Buffer, PakError> PakArchive::read(Guid guid) const {
    const auto *info = find(guid);
    if (info == nullptr) {
        return std::unexpected(PakError::AssetNotFound);
    }
    if (info->size > std::numeric_limits<std::size_t>::max()) {
        return std::unexpected(PakError::AllocationFailed);
    }
    return read(guid, 0, static_cast<std::size_t>(info->size));
}

std::expected<Buffer, PakError> PakArchive::read(Guid guid, std::uint64_t offset, std::size_t count) const try {
    const auto *info = find(guid);
    if (info == nullptr) {
        return std::unexpected(PakError::AssetNotFound);
    }
    if (offset > info->size || count > info->size - offset) {
        return std::unexpected(PakError::RangeOutsideAsset);
    }
    const auto &blocks = m_impl->entries.at(guid).blocks;
    Buffer output;
    output.reserve(count);
    Buffer scratch;
    for (std::size_t remaining = count; remaining > 0;) {
        const auto &block = blocks[static_cast<std::size_t>(offset / block_size)];
        auto decoded = unpackBlock(m_impl->file.getBytes(), block, scratch);
        if (!decoded) {
            return std::unexpected(decoded.error());
        }
        const auto available = decoded->subspan(static_cast<std::size_t>(offset % block_size));
        const auto bytes = available.first(std::min(available.size(), remaining));
        output.insert(output.end(), bytes.begin(), bytes.end());
        offset += bytes.size();
        remaining -= bytes.size();
    }
    if (count == info->size && hashBytes(output) != info->content_hash) {
        return std::unexpected(PakError::IntegrityMismatch);
    }
    return output;
} catch (const std::bad_alloc &) {
    return std::unexpected(PakError::AllocationFailed);
} catch (const std::length_error &) {
    return std::unexpected(PakError::AllocationFailed);
}

std::expected<Buffer, PakError> PakArchive::buildPatchFrom(const PakArchive &base) const try {
    if (!m_impl || !base.m_impl) {
        return std::unexpected(PakError::InvalidInput);
    }
    if (std::ranges::any_of(base.m_impl->entries, [this](const auto &item) { return find(item.first) == nullptr; })) {
        return std::unexpected(PakError::PatchRemovesAssets);
    }
    std::vector<Buffer> payloads;
    std::vector<PakInputAsset> changed;
    for (const auto &[guid, entry] : m_impl->entries) {
        const auto &info = entry.info;
        const auto *previous = base.find(guid);
        if (previous && previous->content_hash == info.content_hash && previous->size == info.size &&
            previous->type == info.type && previous->dependencies == info.dependencies) {
            continue;
        }
        auto bytes = read(guid);
        if (!bytes) {
            return std::unexpected(bytes.error());
        }
        payloads.push_back(std::move(*bytes));
        changed.push_back({guid, info.type, payloads.back(), info.dependencies});
    }
    return writePak(changed, m_impl->game_version);
} catch (const std::bad_alloc &) {
    return std::unexpected(PakError::AllocationFailed);
}

std::expected<void, PakError> PakMounts::mount(PakArchive archive) try {
    m_archives.push_back(std::move(archive));
    return {};
} catch (const std::bad_alloc &) {
    return std::unexpected(PakError::AllocationFailed);
}

const PakArchive *PakMounts::findArchive(Guid guid) const noexcept {
    const auto found = std::find_if(m_archives.rbegin(), m_archives.rend(),
                                    [guid](const auto &archive) { return archive.find(guid) != nullptr; });
    return found == m_archives.rend() ? nullptr : &*found;
}

const PakAssetInfo *PakMounts::find(Guid guid) const noexcept {
    const auto *archive = findArchive(guid);
    return archive == nullptr ? nullptr : archive->find(guid);
}

std::expected<Buffer, PakError> PakMounts::read(Guid guid) const {
    const auto *archive = findArchive(guid);
    if (archive == nullptr) {
        return std::unexpected(PakError::AssetNotFound);
    }
    return archive->read(guid);
}

} // namespace star
