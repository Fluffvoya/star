#pragma once

#include "input/input_actions.hpp"

#include <algorithm>
#include <stdexcept>
#include <utility>

namespace star::sample {

class SampleInput {
  public:
    static SampleInput load(const std::filesystem::path &asset, const std::filesystem::path &profile = {}) {
        return fromDefinitions(input::InputActions::load(asset), profile);
    }

    static SampleInput read(const serialization::ArchiveDocument &document, const std::filesystem::path &profile = {}) {
        return fromDefinitions(input::InputActions::readArchive(document), profile);
    }

  private:
    static SampleInput fromDefinitions(std::expected<input::InputActions, serialization::ArchiveError> definitions,
                                       const std::filesystem::path &profile) {
        if (!definitions) {
            throw std::runtime_error("Cannot load input asset at " + definitions.error().path);
        }
        std::vector<input::BindingOverride> overrides;
        if (!profile.empty() && std::filesystem::exists(profile)) {
            auto loaded = input::loadBindingOverrides(profile);
            if (!loaded) {
                throw std::runtime_error("Cannot load input profile at " + loaded.error().path);
            }
            overrides = std::move(*loaded);
        }
        auto player = definitions->createPlayer(overrides);
        if (!player) {
            throw std::runtime_error("Cannot apply input profile at " + player.error().path);
        }
        return SampleInput{std::move(*player), std::move(*definitions), std::move(overrides), profile};
    }

  public:
    void rebindJump(std::uint32_t key) {
        auto updated = m_overrides;
        input::BindingOverride binding{"Gameplay", "Jump", "Primary", {input::ControlType::Key, key}};
        auto entry = std::ranges::find_if(updated, [&binding](const auto &existing) {
            return existing.map == binding.map && existing.action == binding.action &&
                   existing.binding == binding.binding;
        });
        if (entry == updated.end()) {
            updated.push_back(binding);
        } else {
            *entry = binding;
        }
        if (!m_definitions.createPlayer(updated)) {
            throw std::runtime_error("Cannot rebind the Jump action");
        }
        if (const auto saved = input::saveBindingOverrides(m_profile_path, updated); !saved) {
            throw std::runtime_error("Cannot save binding profile at " + saved.error().path);
        }
        static_cast<void>(player.rebind(binding.map, binding.action, binding.binding, binding.control));
        m_overrides = std::move(updated);
    }

    input::PlayerInput player;

  private:
    SampleInput(input::PlayerInput player_input, input::InputActions definitions,
                std::vector<input::BindingOverride> overrides, std::filesystem::path profile)
        : player(std::move(player_input)), m_definitions(std::move(definitions)), m_overrides(std::move(overrides)),
          m_profile_path(std::move(profile)) {}

    input::InputActions m_definitions;
    std::vector<input::BindingOverride> m_overrides;
    std::filesystem::path m_profile_path;
};

} // namespace star::sample
