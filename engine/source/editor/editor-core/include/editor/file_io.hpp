#pragma once

#include "editor/document.hpp"

#include <string_view>

namespace star::editor {

[[nodiscard]] STAR_EDITORCORE_API std::expected<void, EditorError> writeEditorFile(const std::filesystem::path &path,
                                                                                   std::string_view bytes);

} // namespace star::editor
