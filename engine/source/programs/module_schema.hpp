#pragma once

#include "scene/game_module.hpp"

#include <format>
#include <stdexcept>
#include <string>

namespace star::tool {

// Compare persistent identities and fields, never addresses or compiler-specific layout.
inline std::string moduleSchema(const GameModuleDescriptor *module, std::string_view revision) {
    if (!module || module->abi_version != game_module_abi_version) {
        throw std::runtime_error("Invalid game module ABI");
    }
    auto schema = std::format("Module {} {} {}\n", module->id, module->name, revision);
    for (const auto &object : module->objects) {
        schema += std::format("Object {} {}\n", object.id, object.name);
    }
    for (const auto *type : module->components) {
        if (!type) {
            throw std::runtime_error("Missing component descriptor");
        }
        schema += std::format("Component {} {} {}\n", type->id, type->name, type->version);
        for (const auto &field : type->properties) {
            const auto *nested = field.nestedType();
            schema += std::format("Field {} {} {} {}\n", field.name, static_cast<unsigned>(field.kind),
                                  static_cast<unsigned>(field.flags), nested ? nested->name : "");
        }
    }
    return schema;
}

} // namespace star::tool
