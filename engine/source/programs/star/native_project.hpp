#pragma once

#include <filesystem>
#include <span>
#include <string>
#include <string_view>

namespace star::tool {

bool runProcess(std::span<const std::string> arguments);
std::string utf8Path(const std::filesystem::path &path);
std::filesystem::path pathFromUtf8(std::string_view bytes);
void checkPackageModules(const std::filesystem::path &launcher, std::span<const std::filesystem::path> modules,
                         bool native);
int nativeProject(std::string_view command, std::span<char *> args);

} // namespace star::tool
