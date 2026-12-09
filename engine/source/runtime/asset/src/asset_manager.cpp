#include "asset/asset_manager.hpp"

#include "jobs/jobs.hpp"
#include "serialization/archive.hpp"

#include <atomic>
#include <fstream>
#include <limits>
#include <utility>
#include <variant>
#include <vector>

namespace star {
namespace detail {

using AssetPayload = std::variant<std::vector<std::byte>, TextureAsset, StaticModelAsset, MaterialAsset, AudioClipAsset,
                                  SkinnedModelAsset>;

struct AssetLoadEntry {
    std::atomic<AssetState> state{AssetState::Loading};
    JobHandle job;
    std::expected<AssetPayload, AssetLoadError> result = std::unexpected(AssetLoadError::ReadFailed);
    std::uint32_t idle_frames = 0;

    void publish() noexcept { state.store(result ? AssetState::Ready : AssetState::Failed, std::memory_order_release); }
};

} // namespace detail
namespace {

std::expected<std::vector<std::byte>, AssetLoadError> readBlob(const std::filesystem::path &path) {
    std::error_code error;
    if (!std::filesystem::is_regular_file(path, error)) {
        return std::unexpected(AssetLoadError::ReadFailed);
    }
    std::ifstream input(path, std::ios::binary | std::ios::ate);
    if (!input) {
        return std::unexpected(AssetLoadError::ReadFailed);
    }
    const auto size = static_cast<std::streamoff>(input.tellg());
    if (size < 0 || static_cast<std::uintmax_t>(size) > std::vector<std::byte>().max_size() ||
        size > std::numeric_limits<std::streamsize>::max() || !input.seekg(0)) {
        return std::unexpected(AssetLoadError::ReadFailed);
    }
    std::vector<std::byte> bytes(static_cast<std::size_t>(size));
    if (!bytes.empty() &&
        !input.read(reinterpret_cast<char *>(bytes.data()), static_cast<std::streamsize>(bytes.size()))) {
        return std::unexpected(AssetLoadError::ReadFailed);
    }
    if (input.peek() != std::char_traits<char>::eof() || input.bad()) {
        return std::unexpected(AssetLoadError::ReadFailed);
    }
    return bytes;
}

detail::AssetKind pakKind(std::string_view type) {
    using detail::AssetKind;
    if (type == "Texture") {
        return AssetKind::Texture;
    }
    if (type == "StaticModel") {
        return AssetKind::Model;
    }
    if (type == "SkinnedModel") {
        return AssetKind::SkinnedModel;
    }
    if (type == "Material") {
        return AssetKind::Material;
    }
    if (type == "AudioClip") {
        return AssetKind::AudioClip;
    }
    return AssetKind::Blob;
}

std::expected<detail::AssetPayload, AssetLoadError> decodeAsset(std::vector<std::byte> bytes, detail::AssetKind kind,
                                                               bool cooked) {
    switch (kind) {
    case detail::AssetKind::Blob:
        return bytes;
    case detail::AssetKind::Texture:
        if (auto texture = readTextureAsset(bytes)) {
            return std::move(*texture);
        }
        break;
    case detail::AssetKind::Model:
        if (auto model = readModelAsset(bytes)) {
            return std::move(*model);
        }
        break;
    case detail::AssetKind::Material: {
        const std::string_view text{reinterpret_cast<const char *>(bytes.data()), bytes.size()};
        const auto document = cooked ? serialization::readBinary(bytes) : serialization::readYaml(text);
        if (!document) {
            break;
        }
        if (auto material = readMaterial(*document, cooked ? serialization::LoadPolicy::Strict
                                                           : serialization::LoadPolicy::Preserve)) {
            return std::move(*material);
        }
        break;
    }
    case detail::AssetKind::AudioClip:
        if (auto clip = readAudioClipAsset(bytes)) {
            return std::move(*clip);
        }
        break;
    case detail::AssetKind::SkinnedModel:
        if (auto model = readSkinnedModel(bytes)) {
            return std::move(*model);
        }
        break;
    }
    return std::unexpected(AssetLoadError::DecodeFailed);
}

} // namespace

AssetBlobHandle::AssetBlobHandle(std::shared_ptr<detail::AssetLoadEntry> entry) noexcept : m_entry(std::move(entry)) {}

AssetState AssetBlobHandle::getState() const noexcept {
    return m_entry ? m_entry->state.load(std::memory_order_acquire) : AssetState::Unloaded;
}

std::optional<AssetLoadError> AssetBlobHandle::getError() const noexcept {
    if (getState() == AssetState::Failed) {
        return m_entry->result.error();
    }
    return std::nullopt;
}

std::span<const std::byte> AssetBlobHandle::getBytes() const noexcept {
    if (getState() == AssetState::Ready) {
        if (const auto *bytes = std::get_if<std::vector<std::byte>>(&*m_entry->result)) {
            return *bytes;
        }
    }
    return {};
}

const TextureAsset *AssetBlobHandle::getTexture() const noexcept {
    return getState() == AssetState::Ready ? std::get_if<TextureAsset>(&*m_entry->result) : nullptr;
}

const StaticModelAsset *AssetBlobHandle::getModel() const noexcept {
    return getState() == AssetState::Ready ? std::get_if<StaticModelAsset>(&*m_entry->result) : nullptr;
}

const SkinnedModelAsset *AssetBlobHandle::getSkinnedModel() const noexcept {
    return getState() == AssetState::Ready ? std::get_if<SkinnedModelAsset>(&*m_entry->result) : nullptr;
}

const MaterialAsset *AssetBlobHandle::getMaterial() const noexcept {
    return getState() == AssetState::Ready ? std::get_if<MaterialAsset>(&*m_entry->result) : nullptr;
}

const AudioClipAsset *AssetBlobHandle::getAudioClip() const noexcept {
    return getState() == AssetState::Ready ? std::get_if<AudioClipAsset>(&*m_entry->result) : nullptr;
}

AssetManager::AssetManager(std::uint32_t retention_frames) : m_retention_frames(retention_frames) {}

AssetManager::~AssetManager() {
    for (auto &[guid, entry] : m_loaded) {
        if (entry->state.load(std::memory_order_relaxed) == AssetState::Loading) {
            entry->job.wait();
            entry->publish();
        }
    }
}

std::expected<void, AssetLoadError> AssetManager::registerBlob(Guid guid, const std::filesystem::path &path) {
    return registerSource(guid, path, detail::AssetKind::Blob);
}

std::expected<void, PakError> AssetManager::mountPak(PakArchive archive) {
    auto mounted = m_paks.mount(archive);
    if (!mounted) {
        return mounted;
    }
    for (auto it = m_loaded.begin(); it != m_loaded.end();) {
        if (archive.find(it->first) == nullptr) {
            ++it;
            continue;
        }
        const auto &entry = it->second;
        if (entry->state.load(std::memory_order_relaxed) == AssetState::Loading) {
            entry->job.wait();
            entry->publish();
        }
        it = m_loaded.erase(it);
    }
    return {};
}

std::expected<void, AssetLoadError> AssetManager::registerSource(Guid guid, const std::filesystem::path &path,
                                                                 detail::AssetKind kind) {
    std::error_code error;
    const auto absolute = std::filesystem::absolute(path, error);
    if (!guid.isValid() || path.empty() || error) {
        return std::unexpected(AssetLoadError::InvalidSource);
    }
    if (!m_sources.try_emplace(guid, Source{absolute, kind}).second) {
        return std::unexpected(AssetLoadError::DuplicateGuid);
    }
    return {};
}

std::expected<AssetBlobHandle, AssetLoadError> AssetManager::loadAsync(Guid guid) {
    return loadSourceAsync(guid, detail::AssetKind::Blob);
}

std::expected<AssetBlobHandle, AssetLoadError> AssetManager::loadSourceAsync(Guid guid, detail::AssetKind kind) {
    const auto *archive = m_paks.findArchive(guid);
    const auto source = m_sources.find(guid);
    if (archive == nullptr && source == m_sources.end()) {
        return std::unexpected(AssetLoadError::NotRegistered);
    }
    if ((archive != nullptr ? pakKind(archive->find(guid)->type) : source->second.kind) != kind) {
        return std::unexpected(AssetLoadError::TypeMismatch);
    }
    if (const auto loaded = m_loaded.find(guid); loaded != m_loaded.end()) {
        loaded->second->idle_frames = 0;
        return AssetBlobHandle(loaded->second);
    }
    auto entry = std::make_shared<detail::AssetLoadEntry>();
    m_loaded.emplace(guid, entry);
    try {
        // The manager retains loading entries through completion, including at shutdown.
        entry->job = Jobs::run(
            [pending = entry.get(), guid, kind, pak = archive != nullptr ? std::optional(*archive) : std::nullopt,
             path = archive == nullptr ? source->second.path : std::filesystem::path{}]() noexcept {
                try {
                    auto bytes = pak ? pak->read(guid).transform_error([](PakError) { return AssetLoadError::ReadFailed; })
                                     : readBlob(path);
                    pending->result = std::move(bytes).and_then(
                        [kind, cooked = pak.has_value()](auto data) { return decodeAsset(std::move(data), kind, cooked); });
                } catch (...) {
                    pending->result = std::unexpected(AssetLoadError::ReadFailed);
                }
            },
            JobPriority::Background);
    } catch (...) {
        m_loaded.erase(guid);
        return std::unexpected(AssetLoadError::ReadFailed);
    }
    return AssetBlobHandle(std::move(entry));
}

std::expected<AssetBlobHandle, AssetLoadError> AssetManager::load(Guid guid) { return finishLoad(loadAsync(guid)); }

std::expected<AssetBlobHandle, AssetLoadError>
AssetManager::finishLoad(std::expected<AssetBlobHandle, AssetLoadError> handle) {
    if (!handle) {
        return handle;
    }
    auto &entry = *handle->m_entry;
    if (handle->getState() == AssetState::Loading) {
        entry.job.wait();
        entry.publish();
    }
    if (const auto error = handle->getError()) {
        return std::unexpected(*error);
    }
    return handle;
}

void AssetManager::processCompletedLoads() noexcept {
    for (auto it = m_loaded.begin(); it != m_loaded.end();) {
        const auto &entry = it->second;
        if (entry->state.load(std::memory_order_relaxed) == AssetState::Loading) {
            if (!entry->job.isComplete()) {
                ++it;
                continue;
            }
            entry->publish();
        }
        if (entry.use_count() > 1) {
            entry->idle_frames = 0;
        } else if (m_retention_frames == 0 || ++entry->idle_frames >= m_retention_frames) {
            it = m_loaded.erase(it);
            continue;
        }
        ++it;
    }
}

} // namespace star
