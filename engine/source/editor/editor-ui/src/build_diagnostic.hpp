#pragma once

#include <cstdint>
#include <expected>
#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace star::editor {

struct BuildDiagnostic {
    std::filesystem::path file;
    std::uint32_t line = 0;
    std::uint32_t column = 0;
    bool warning = false;
};

struct SourcePreview {
    std::string location;
    std::vector<std::string> lines;
    std::uint32_t first_line = 0;
    std::uint32_t highlight = 0;
};

// Parsing a compiler message grants no access to the path it contains.
[[nodiscard]] std::optional<BuildDiagnostic> parseBuildDiagnostic(std::string_view message);
[[nodiscard]] std::optional<std::filesystem::path> resolveDiagnosticFile(const std::filesystem::path &root,
                                                                         const std::filesystem::path &build_directory,
                                                                         const std::filesystem::path &file);
[[nodiscard]] std::expected<SourcePreview, std::string> readSourcePreview(const std::filesystem::path &root,
                                                                          const BuildDiagnostic &diagnostic);

} // namespace star::editor
