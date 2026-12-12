#include "asset/asset_manager.hpp"
#include "asset/pak.hpp"
#include "test_support.hpp"

#include <algorithm>
#include <array>
#include <filesystem>
#include <fstream>

namespace {

using namespace star;

struct PakFile {
    std::filesystem::path path = std::filesystem::temp_directory_path() / (Guid::generate().toString() + ".pak");

    ~PakFile() {
        std::error_code ignored;
        std::filesystem::remove(path, ignored);
    }

    void write(std::span<const std::byte> bytes) const {
        std::ofstream file(path, std::ios::binary);
        file.write(reinterpret_cast<const char *>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
        file.close();
        STAR_CHECK(file.good());
    }
};

STAR_TEST(pakRoundTripsBothCodecsAndReadsAcrossBlockBoundaries) {
    constexpr std::size_t block_size = 256 * 1024;
    const auto a = Guid::generate();
    const auto b = Guid::generate();
    const auto empty = Guid::generate();
    std::vector<std::byte> payload(block_size + 37, std::byte{11});
    std::fill(payload.begin() + block_size, payload.end(), std::byte{17});
    const std::array dependencies{b, b};
    std::array sources{PakInputAsset{a, "Blob", payload, dependencies},
                       PakInputAsset{b, "Blob", payload, {}, PakCompression::Lz4},
                       PakInputAsset{empty, "Scene", {}, {}}};
    const auto encoded = writePak(sources);
    STAR_CHECK(encoded && encoded->size() < payload.size());
    std::ranges::reverse(sources);
    STAR_CHECK(writePak(sources) == encoded);
    const PakFile file;
    file.write(*encoded);
    const auto archive = PakArchive::open(file.path);
    STAR_CHECK(archive && archive->find(a)->dependencies == std::vector{b});
    STAR_CHECK(archive->find(empty)->size == 0 && archive->find(empty)->type == "Scene");
    STAR_CHECK(archive->read(a) == payload && archive->read(b) == payload);
    const auto region = archive->read(b, block_size - 2, 5);
    STAR_CHECK(region && std::ranges::equal(*region, std::span(payload).subspan(block_size - 2, 5)));
    STAR_CHECK(archive->read(empty)->empty());
    const auto outside = archive->read(a, payload.size(), 1);
    STAR_CHECK(!outside && outside.error() == PakError::RangeOutsideAsset);
}

STAR_TEST(pakPatchIncludesOnlyNewAndChangedEntries) {
    const auto untouched = Guid::generate();
    const auto changed = Guid::generate();
    const auto added = Guid::generate();
    const std::array old_data{std::byte{1}};
    const std::array new_data{std::byte{2}};
    const std::array dependencies{added};
    const std::array before{PakInputAsset{untouched, "Blob", old_data, {}},
                            PakInputAsset{changed, "Blob", old_data, {}}};
    const std::array after{before[0], PakInputAsset{changed, "Blob", old_data, dependencies},
                           PakInputAsset{added, "Blob", new_data, {}}};
    PakFile base_file;
    PakFile updated_file;
    PakFile patch_file;
    const auto old_pak = writePak(before);
    const auto version = parsePakGameVersion("2.5.3");
    STAR_CHECK(version && version->major == 2 && version->minor == 5 && version->patch == 3);
    STAR_CHECK(!parsePakGameVersion("2.05.3") && !parsePakGameVersion("65536.0.0"));
    const auto new_pak = writePak(after, version);
    STAR_CHECK(old_pak && new_pak);
    base_file.write(*old_pak);
    updated_file.write(*new_pak);
    const auto base = PakArchive::open(base_file.path);
    const auto updated = PakArchive::open(updated_file.path);
    STAR_CHECK(base && updated);
    STAR_CHECK(!base->getGameVersion() && updated->getGameVersion() == version);
    const auto patch = updated->buildPatchFrom(*base);
    STAR_CHECK(patch);
    patch_file.write(*patch);
    const auto patch_archive = PakArchive::open(patch_file.path);
    STAR_CHECK(patch_archive);
    STAR_CHECK(patch_archive->getGameVersion() == version);
    STAR_CHECK(!patch_archive->find(untouched));
    const auto *entry = patch_archive->find(changed);
    STAR_CHECK(entry && entry->dependencies == std::vector{added});
    STAR_CHECK(patch_archive->read(added) == std::vector(new_data.begin(), new_data.end()));
    const auto removal = base->buildPatchFrom(*updated);
    STAR_CHECK(!removal && removal.error() == PakError::PatchRemovesAssets);
}

STAR_TEST(pakRejectsCorruptBlocksAndMalformedMetadata) {
    const auto guid = Guid::generate();
    const std::array payload{std::byte{42}, std::byte{11}};
    const std::array sources{PakInputAsset{guid, "Blob", payload, {}, PakCompression::Stored}};
    const auto encoded = writePak(sources);
    STAR_CHECK(encoded);
    const auto duplicate = writePak(std::array{sources[0], sources[0]});
    STAR_CHECK(!duplicate && duplicate.error() == PakError::InvalidInput);

    const PakFile corrupt;
    auto bytes = *encoded;
    bytes[32] ^= std::byte{1};
    corrupt.write(bytes);
    const auto archive = PakArchive::open(corrupt.path);
    STAR_CHECK(archive);
    const auto read = archive->read(guid, 0, 1);
    STAR_CHECK(!read && read.error() == PakError::IntegrityMismatch);

    const PakFile malformed;
    bytes = *encoded;
    bytes.pop_back();
    malformed.write(bytes);
    STAR_CHECK(PakArchive::open(malformed.path).error() == PakError::InvalidArchive);
    bytes = *encoded;
    bytes[12] = std::byte{1};
    malformed.write(bytes);
    STAR_CHECK(PakArchive::open(malformed.path).error() == PakError::UnsupportedFlags);
}

STAR_TEST(assetManagerMountsPaksAndRetainsExistingHandlesAcrossPatchMounts) {
    const auto guid = Guid::generate();
    const auto other = Guid::generate();
    const auto material_guid = Guid::generate();
    MaterialAsset material;
    material.shader = Guid::generate();
    const auto document = writeMaterial(material);
    STAR_CHECK(document);
    const auto material_bytes = serialization::writeBinary(*document);
    STAR_CHECK(material_bytes);
    const std::array base_bytes{std::byte{1}};
    const std::array patch_bytes{std::byte{2}};
    const std::array base_assets{PakInputAsset{guid, "Blob", base_bytes, {}},
                                 PakInputAsset{other, "Blob", base_bytes, {}},
                                 PakInputAsset{material_guid, "Material", *material_bytes, {}}};
    const std::array patch_assets{PakInputAsset{guid, "Blob", patch_bytes, {}}};
    const PakFile base;
    const PakFile patch;
    const auto encoded_base = writePak(base_assets);
    const auto encoded_patch = writePak(patch_assets);
    STAR_CHECK(encoded_base && encoded_patch);
    base.write(*encoded_base);
    patch.write(*encoded_patch);
    const auto base_archive = PakArchive::open(base.path);
    const auto patch_archive = PakArchive::open(patch.path);
    STAR_CHECK(base_archive && patch_archive);
    AssetManager assets;
    STAR_CHECK(assets.mountPak(*base_archive));
    const auto pending = assets.loadAsync(guid);
    STAR_CHECK(pending);
    STAR_CHECK(assets.mountPak(*patch_archive));
    STAR_CHECK(pending->getState() == AssetState::Ready && std::ranges::equal(pending->getBytes(), base_bytes));
    const auto updated = assets.load(guid);
    STAR_CHECK(updated && std::ranges::equal(updated->getBytes(), patch_bytes));
    const auto unchanged = assets.load(other);
    STAR_CHECK(unchanged && std::ranges::equal(unchanged->getBytes(), base_bytes));
    const auto decoded = assets.load<MaterialAsset>(material_guid);
    STAR_CHECK(decoded && decoded->get() != nullptr && *decoded->get() == material);
}

} // namespace
