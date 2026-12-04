#include "editor/texture_preview.hpp"

#include <format>

namespace star::editor {
namespace {

std::string_view formatName(TextureFormat format) {
    switch (format) {
    case TextureFormat::Bc1:
        return "BC1";
    case TextureFormat::Bc3:
        return "BC3";
    case TextureFormat::Rgba8:
        break;
    }
    return "RGBA8";
}

std::string_view colourSpaceName(TextureColorSpace space) {
    switch (space) {
    case TextureColorSpace::Linear:
        return "Linear";
    case TextureColorSpace::Normal:
        return "Normal";
    case TextureColorSpace::Color:
        break;
    }
    return "Color";
}

std::string_view channelName(TextureChannel channel) {
    switch (channel) {
    case TextureChannel::Red:
        return "R";
    case TextureChannel::Green:
        return "G";
    case TextureChannel::Blue:
        return "B";
    case TextureChannel::Alpha:
        return "A";
    case TextureChannel::Rgba:
        break;
    }
    return "RGBA";
}

} // namespace

TexturePreviewInfo describeTexture(const TextureAsset &texture, TextureChannel channel) {
    TexturePreviewInfo info;
    info.format = formatName(texture.format);
    info.colour_space = colourSpaceName(texture.usage);
    info.mip_count = static_cast<std::uint32_t>(texture.mips.size());
    info.channel = channel;
    info.channel_name = channelName(channel);
    if (!texture.mips.empty()) {
        info.width = texture.mips.front().width;
        info.height = texture.mips.front().height;
    }
    std::size_t bytes = 0;
    for (const auto &mip : texture.mips) {
        bytes += mip.data.size();
    }
    info.resident_bytes = static_cast<std::uint32_t>(bytes);
    info.rows.push_back(std::format("Size: {}x{}", info.width, info.height));
    info.rows.push_back(std::format("Mips: {}", info.mip_count));
    info.rows.push_back(std::format("Format: {}", info.format));
    info.rows.push_back(std::format("Colour space: {}", info.colour_space));
    info.rows.push_back(std::format("Memory: {} KiB", (static_cast<double>(info.resident_bytes) / 1024.0)));
    info.rows.push_back(std::format("Channel: {}", info.channel_name));
    return info;
}

} // namespace star::editor
