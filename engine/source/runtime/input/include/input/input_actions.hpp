#pragma once

#include "input/player_input.hpp"
#include "serialization/archive.hpp"

#include <filesystem>

namespace star::input {

struct BindingOverride {
    std::string map;
    std::string action;
    std::string binding;
    Control control;

    friend bool operator==(const BindingOverride &, const BindingOverride &) = default;
};

class STAR_INPUT_API InputActions final {
  public:
    [[nodiscard]] static std::expected<InputActions, serialization::ArchiveError> readYaml(std::string_view source);
    [[nodiscard]] static std::expected<InputActions, serialization::ArchiveError>
    readArchive(const serialization::ArchiveDocument &document);
    [[nodiscard]] static std::expected<InputActions, serialization::ArchiveError>
    load(const std::filesystem::path &path);

    [[nodiscard]] std::expected<PlayerInput, serialization::ArchiveError>
    createPlayer(std::span<const BindingOverride> overrides = {}) const;

  private:
    explicit InputActions(std::vector<ActionMap> maps);
    std::vector<ActionMap> m_maps;
};

[[nodiscard]] STAR_INPUT_API std::expected<std::vector<BindingOverride>, serialization::ArchiveError>
loadBindingOverrides(const std::filesystem::path &path);

[[nodiscard]] STAR_INPUT_API std::expected<void, serialization::ArchiveError>
saveBindingOverrides(const std::filesystem::path &path, std::span<const BindingOverride> overrides);

} // namespace star::input
