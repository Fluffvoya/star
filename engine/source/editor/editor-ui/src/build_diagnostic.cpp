#include "build_diagnostic.hpp"

#include <algorithm>
#include <array>
#include <charconv>
#include <fstream>
#include <system_error>

namespace star::editor {
namespace {

namespace fs = std::filesystem;

std::string_view trim(std::string_view text) {
    const auto first = text.find_first_not_of(" \t");
    return first == text.npos ? std::string_view{} : text.substr(first, text.find_last_not_of(" \t") - first + 1);
}

bool number(std::string_view text, std::uint32_t &value) {
    text = trim(text);
    if (text.empty()) {
        return false;
    }
    const auto [end, error] = std::from_chars(text.data(), text.data() + text.size(), value);
    return error == std::errc{} && end == text.data() + text.size() && value > 0;
}

bool isSourceFile(const fs::path &path) {
    constexpr std::array extensions{u8".cpp", u8".cc",  u8".cxx", u8".c",   u8".mm",  u8".hpp", u8".hh",  u8".hxx",
                                    u8".h",   u8".inl", u8".ipp", u8".tpp", u8".inc", u8".ixx", u8".cppm"};
    auto extension = path.extension().u8string();
    for (auto &ch : extension) {
        if (ch >= 'A' && ch <= 'Z') {
            ch = static_cast<char8_t>(ch - 'A' + 'a');
        }
    }
    return std::ranges::find(extensions, extension) != extensions.end();
}

bool inside(const fs::path &root, const fs::path &path) {
    const auto relative = path.lexically_relative(root);
    return !relative.empty() && *relative.begin() != ".." && relative != ".";
}

std::optional<BuildDiagnostic> parseLocation(std::string_view prefix, bool warning) {
    BuildDiagnostic diagnostic;
    diagnostic.warning = warning;
    if (prefix.ends_with(')')) {
        // MSVC: file(line[,column])
        const auto open = prefix.rfind('(');
        if (open == prefix.npos) {
            return {};
        }
        const auto position = prefix.substr(open + 1, prefix.size() - open - 2);
        const auto comma = position.find(',');
        if (!number(position.substr(0, comma), diagnostic.line) ||
            (comma != position.npos && !number(position.substr(comma + 1), diagnostic.column))) {
            return {};
        }
        prefix = prefix.substr(0, open);
    } else {
        // Clang: file:line[:column]. Work backwards to preserve a Windows drive letter.
        const auto last = prefix.rfind(':');
        if (last == prefix.npos || !number(prefix.substr(last + 1), diagnostic.line)) {
            return {};
        }
        prefix = prefix.substr(0, last);
        const auto previous = prefix.rfind(':');
        if (previous != prefix.npos && previous != 1) {
            diagnostic.column = diagnostic.line;
            if (!number(prefix.substr(previous + 1), diagnostic.line)) {
                return {};
            }
            prefix = prefix.substr(0, previous);
        }
    }
    prefix = trim(prefix);
    if (prefix.size() > 1 && prefix.front() == '"' && prefix.back() == '"') {
        prefix = prefix.substr(1, prefix.size() - 2);
    }
    if (prefix.empty() || std::ranges::any_of(prefix, [](unsigned char ch) { return ch < 32 || ch == '"'; })) {
        return {};
    }
    try {
        diagnostic.file = fs::path(std::u8string(prefix.begin(), prefix.end()));
    } catch (const std::system_error &) {
        return {};
    }
    return diagnostic;
}

} // namespace

std::optional<BuildDiagnostic> parseBuildDiagnostic(std::string_view message) {
    for (auto pos = message.find(':'); pos != message.npos; pos = message.find(':', pos + 1)) {
        const auto detail = trim(message.substr(pos + 1));
        const bool warning =
            detail.starts_with("warning:") || detail.starts_with("warning ") || detail.starts_with("警告 ");
        if (warning || detail.starts_with("error:") || detail.starts_with("error ") ||
            detail.starts_with("fatal error:") || detail.starts_with("fatal error ") || detail.starts_with("错误 ") ||
            detail.starts_with("致命错误 ")) {
            return parseLocation(trim(message.substr(0, pos)), warning);
        }
    }
    return {};
}

std::optional<fs::path> resolveDiagnosticFile(const fs::path &root, const fs::path &build_directory,
                                              const fs::path &file) {
    // Reject network/device paths, drive-relative paths, alternate streams and non-source extensions.
    const auto name = file.u8string();
    if (root.empty() || name.empty() || name.contains(u8'\0') ||
        (name.size() >= 2 && name.find_first_not_of(u8"/\\") >= 2) || (file.has_root_path() && !file.is_absolute()) ||
        name.find(u8':', file.has_root_name() ? 2 : 0) != name.npos || !isSourceFile(file)) {
        return {};
    }
    std::error_code error;
    const auto base = fs::absolute(root, error).lexically_normal();
    if (error) {
        return {};
    }
    const auto canonical_root = fs::canonical(base, error);
    if (error) {
        return {};
    }
    // Ninja emits paths relative to the build tree. Some tools use the project root instead.
    for (const auto &parent : {build_directory, base}) {
        const auto candidate = fs::absolute(parent / file, error).lexically_normal();
        if (error || (!inside(base, candidate) && !inside(canonical_root, candidate))) {
            continue;
        }
        const auto canonical_file = fs::canonical(candidate, error);
        if (!error && inside(canonical_root, canonical_file) && isSourceFile(canonical_file) &&
            fs::is_regular_file(canonical_file, error)) {
            return canonical_file;
        }
    }
    return {};
}

std::expected<SourcePreview, std::string> readSourcePreview(const fs::path &root, const BuildDiagnostic &diagnostic) {
    // Recheck after the click. The source may have been deleted or replaced since compilation.
    const auto file = resolveDiagnosticFile(root, root, diagnostic.file);
    if (!file || !diagnostic.line) {
        return std::unexpected("Source is unavailable or outside this project.");
    }
    constexpr std::size_t max_bytes = 4 * 1024 * 1024;
    std::error_code error;
    const auto size = fs::file_size(*file, error);
    if (error || size > max_bytes) {
        return std::unexpected("Cannot read source or file exceeds the 4 MiB preview limit.");
    }
    std::ifstream input(*file, std::ios::binary);
    std::string contents(static_cast<std::size_t>(size), '\0');
    if (!input.read(contents.data(), static_cast<std::streamsize>(size)) || contents.contains('\0')) {
        return std::unexpected("Cannot read source as text.");
    }
    const auto path = file->u8string();
    SourcePreview result;
    result.location.assign(reinterpret_cast<const char *>(path.data()), path.size());
    result.location += ":" + std::to_string(diagnostic.line);
    if (diagnostic.column) {
        result.location += ":" + std::to_string(diagnostic.column);
    }
    constexpr std::uint32_t context = 12;
    result.highlight = diagnostic.line;
    result.first_line = diagnostic.line > context ? diagnostic.line - context : 1;
    std::string_view remaining(contents);
    if (remaining.starts_with("\xEF\xBB\xBF")) {
        remaining.remove_prefix(3);
    }
    for (std::uint32_t line = 1; !remaining.empty(); ++line) {
        const auto end = remaining.find('\n');
        if (line >= result.first_line) {
            auto text = remaining.substr(0, end);
            if (text.ends_with('\r')) {
                text.remove_suffix(1);
            }
            // Bound per-frame glyph work even for generated files containing very long single lines.
            constexpr std::size_t max_line_bytes = 4096;
            if (text.size() > max_line_bytes) {
                auto limit = max_line_bytes;
                while (limit > 0 && (static_cast<unsigned char>(text[limit]) & 0xC0) == 0x80) {
                    --limit;
                }
                result.lines.emplace_back(std::string(text.substr(0, limit)) + " ...");
            } else {
                result.lines.emplace_back(text);
            }
        }
        if (end == remaining.npos || (line >= diagnostic.line && line - diagnostic.line == context)) {
            break;
        }
        remaining.remove_prefix(end + 1);
    }
    if (result.lines.size() <= result.highlight - result.first_line) {
        return std::unexpected("Diagnostic line no longer exists. Rebuild to refresh diagnostics.");
    }
    return result;
}

} // namespace star::editor
