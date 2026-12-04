#pragma once

#include "asset/texture_asset.hpp"
#include "editor/export.hpp"

#include <cstdint>
#include <string>
#include <vector>

namespace star::editor {

// Channel isolation of the texture preview. The panel samples one channel and shows it as grey.
enum class TextureChannel : std::uint8_t { Rgba, Red, Green, Blue, Alpha };

// Read-only summary of a cooked texture for the preview panel.
struct TexturePreviewInfo {
    std::uint32_t width = 0;
    std::uint32_t height = 0;
    std::uint32_t mip_count = 0;
    // Format label of the cooked payload, for example "BC1".
    std::string format;
    std::string colour_space;
    // Bytes the whole mip chain occupies in memory.
    std::uint32_t resident_bytes = 0;
    TextureChannel channel = TextureChannel::Rgba;
    std::string channel_name;
    // Panel rows, already formatted as "Label: value".
    std::vector<std::string> rows;
};

[[nodiscard]] STAR_EDITORCORE_API TexturePreviewInfo describeTexture(const TextureAsset &texture,
                                                                     TextureChannel channel = TextureChannel::Rgba);

} // namespace star::editor
