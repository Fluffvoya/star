#include "asset/asset_manager.hpp"
#include "asset/game_manifest.hpp"
#include "core/config.hpp"
#include "core/log.hpp"
#include "platform/platform.hpp"
#include "scene/scene_archive.hpp"
#include "scene/world.hpp"
#include "static_game_modules.hpp"

#include <SDL3/SDL_filesystem.h>

#include <algorithm>
#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <format>
#include <fstream>
#if defined(STAR_GAME_CONSOLE)
#include <iostream>
#endif
#include <stdexcept>
#include <thread>

#if defined(_WIN32)
// clang-format off
#include <windows.h>
#include <dbghelp.h>
// clang-format on
#endif

namespace {

using namespace star;
namespace fs = std::filesystem;
const LogCategory game_log("Game");

#if defined(_WIN32)
fs::path dump_path;

LONG WINAPI writeCrashDump(EXCEPTION_POINTERS *exception) {
    const HANDLE file =
        CreateFileW(dump_path.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file != INVALID_HANDLE_VALUE) {
        MINIDUMP_EXCEPTION_INFORMATION info{GetCurrentThreadId(), exception, FALSE};
        const bool written = MiniDumpWriteDump(GetCurrentProcess(), GetCurrentProcessId(), file, MiniDumpNormal, &info,
                                               nullptr, nullptr);
        CloseHandle(file);
        if (!written) {
            DeleteFileW(dump_path.c_str());
        }
    }
    return EXCEPTION_CONTINUE_SEARCH;
}
#endif

fs::path userDirectory(std::string game) {
    for (auto &ch : game) {
        if (!((ch >= 'a' && ch <= 'z') || (ch >= 'A' && ch <= 'Z') || (ch >= '0' && ch <= '9'))) {
            ch = '_';
        }
    }
    const auto folder = "star-" + game;
#if defined(_WIN32)
    if (const auto root = _wgetenv(L"LOCALAPPDATA"); root && fs::path(root).is_absolute()) {
        return fs::path(root) / "Star" / folder;
    }
#else
#if !defined(__APPLE__)
    if (const auto root = std::getenv("XDG_DATA_HOME"); root && fs::path(root).is_absolute()) {
        return fs::path(root) / folder;
    }
#endif
    if (const auto root = std::getenv("HOME"); root && fs::path(root).is_absolute()) {
#if defined(__APPLE__)
        return fs::path(root) / "Library" / "Application Support" / folder;
#else
        return fs::path(root) / ".local" / "share" / folder;
#endif
    }
#endif
    throw std::runtime_error("Cannot locate the user data directory");
}

struct PlayerSettings {
    CVar<int> quality{"Game.Quality", 2, "Quality tier (0-3)", CVarFlags::Scalability};
    CVar<float> volume{"Game.Volume", 1.0F, "Master volume (0-1)"};
    CVar<int> jump{"Game.Jump", 44, "Jump key (SDL scancode)"};
    CVar<int> left{"Game.Left", 4, "Left key (SDL scancode)"};
    CVar<int> right{"Game.Right", 7, "Right key (SDL scancode)"};

    std::string serialize() const {
        const auto tier = quality.get().value();
        const auto master = volume.get().value();
        const auto key = [](const CVar<int> &binding) {
            const auto code = binding.get().value();
            if (code <= 0 || code >= 512) {
                throw std::runtime_error("Invalid key binding");
            }
            return code;
        };
        if (tier < 0 || tier > 3 || master < 0 || master > 1) {
            throw std::runtime_error("Invalid player settings");
        }
        return std::format(
            "CVars:\n  Game.Quality: {}\n  Game.Volume: {}\n  Game.Jump: {}\n  Game.Left: {}\n  Game.Right: {}\n", tier,
            master, key(jump), key(left), key(right));
    }

    void save(const fs::path &path) const {
        const auto data = serialize();
        const auto temporary = path.parent_path() / (Guid::generate().toString() + ".tmp");
        try {
            std::ofstream stream;
            stream.exceptions(std::ios::failbit | std::ios::badbit);
            stream.open(temporary, std::ios::binary);
            stream << data;
            stream.close();
            fs::rename(temporary, path);
        } catch (...) {
            std::error_code ignored;
            fs::remove(temporary, ignored);
            throw;
        }
    }
};

#if defined(STAR_GAME_CONSOLE)
void runConsole(const PlayerSettings &settings) {
    std::cout << "show | Game.Name=value | play\n" << settings.serialize();
    std::string line;
    while (std::getline(std::cin, line) && line != "play") {
        if (line == "show") {
            std::cout << settings.serialize();
            continue;
        }
        const auto split = line.find('=');
        if (split == std::string::npos || !CVarRegistry::setFromString(line.substr(0, split), line.substr(split + 1))) {
            std::cerr << "Invalid CVar assignment\n";
        }
    }
}
#endif

int runGame(bool verify, [[maybe_unused]] bool console) {
    const auto *base = SDL_GetBasePath();
    if (!base) {
        throw std::runtime_error("Cannot locate the game directory");
    }
    const fs::path directory(std::u8string(reinterpret_cast<const char8_t *>(base)));
#if defined(__APPLE__)
    const auto content = directory;
#else
    const auto content = directory / "Content";
#endif
    AssetManager assets;
    PakMounts mounts;
    const auto mount = [&](const fs::path &path) {
        auto archive = PakArchive::open(path);
        if (!archive || !mounts.mount(*archive) || !assets.mountPak(std::move(*archive))) {
            throw std::runtime_error("Cannot open or mount " + path.string());
        }
    };
    mount(content / "Game.pak");
    if (const auto patches = content / "Patches"; fs::exists(patches)) {
        std::vector<fs::path> paths;
        for (const auto &file : fs::directory_iterator(patches)) {
            if (file.is_regular_file() && file.path().extension() == ".pak") {
                paths.push_back(file.path());
            }
        }
        std::ranges::sort(paths);
        for (const auto &path : paths) {
            mount(path);
        }
    }
    const auto manifest_bytes = mounts.read(game_manifest_guid);
    if (!manifest_bytes) {
        throw std::runtime_error("Game.pak has no game manifest");
    }
    const auto manifest = serialization::readBinary(*manifest_bytes);
    if (!manifest || manifest->type_name != "star::GameManifest" || manifest->version != 1) {
        throw std::runtime_error("Invalid game manifest");
    }
    const auto &name = std::get<std::string>(manifest->fields.at("Name").value);
    const auto &guid = std::get<std::string>(manifest->fields.at("StartupScene").value);
    const auto startup = Guid::parse(guid);
    const auto *scene = startup ? mounts.find(*startup) : nullptr;
    if (name.empty() || !scene || scene->type != "Scene") {
        throw std::runtime_error("Invalid startup scene in game manifest");
    }
    const auto user = userDirectory(name);
    fs::create_directories(user / "Logs");
    if (!log::setFileSink(user / "Logs" / "game.log")) {
        throw std::runtime_error("Cannot open the user log");
    }
#if defined(_WIN32)
    dump_path = user / "Logs" / ("crash-" + Guid::generate().toString() + ".dmp");
    SetUnhandledExceptionFilter(writeCrashDump);
#endif
    PlayerSettings player;
    const auto preferences = user / "player.yaml";
    ConfigFiles config_files;
    if (const auto settings = user / "settings.yaml"; fs::exists(settings)) {
        config_files.project = settings;
    }
    if (fs::exists(preferences)) {
        config_files.user = preferences;
    }
    const auto config = Config::load(config_files, {});
    if (!config || !config->applyCVars()) {
        throw std::runtime_error("Cannot apply user settings");
    }

    const auto initial = player.serialize();
#if defined(STAR_GAME_CONSOLE)
    if (console) {
        runConsole(player);
        static_cast<void>(player.serialize());
    }
#endif
    World world;
    world.setAssetManager(&assets);
    for (const auto module : static_game_modules) {
        const auto *descriptor = module();
        if (!descriptor || !world.registerStaticGameModule(*descriptor)) {
            throw std::runtime_error("Cannot register a statically linked game module");
        }
    }
    const auto bytes = assets.load(*startup);
    if (!bytes || !loadSceneBinary(world, bytes->getBytes(), serialization::LoadPolicy::Strict) || !world.beginPlay()) {
        throw std::runtime_error("Cannot start the cooked scene");
    }
    log::info(game_log, "Started {}", name);
#if defined(STAR_TEST_CRASH_DUMP)
    SetErrorMode(SEM_FAILCRITICALERRORS | SEM_NOGPFAULTERRORBOX);
    RaiseException(0xe0425354, EXCEPTION_NONCONTINUABLE, 0, nullptr);
#endif
    if (verify) {
        if (!world.tick(1.0F / 60.0F)) {
            throw std::runtime_error("Cooked scene tick failed");
        }
    } else {
        auto platform = PlatformContext::initialize();
        auto window = platform ? createWindow({.title = name}) : nullptr;
        if (!window || !*window) {
            throw std::runtime_error("Cannot create the game window");
        }
        auto previous = std::chrono::steady_clock::now();
        while (!(*window)->shouldClose()) {
            static_cast<void>((*window)->pollEvents());
            const auto now = std::chrono::steady_clock::now();
            if (!world.tick(std::min(std::chrono::duration<float>(now - previous).count(), 0.25F))) {
                throw std::runtime_error("Cooked scene tick failed");
            }
            previous = now;
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
        }
    }
    if (!world.endPlay()) {
        return 1;
    }
    if (!fs::exists(preferences) || initial != player.serialize()) {
        player.save(preferences);
    }
    return 0;
}

} // namespace

int main(int argc, char **argv) {
    bool verify = false;
    bool console = false;
    for (int i = 1; i < argc; ++i) {
        const std::string_view option(argv[i]);
        if (option == "--verify" && !verify) {
            verify = true;
#if defined(STAR_GAME_CONSOLE)
        } else if (option == "--console" && !console) {
            console = true;
#endif
        } else {
            return 2;
        }
    }
    try {
        return runGame(verify, console);
    } catch (const std::exception &error) {
        log::error(game_log, "{}", error.what());
        return 1;
    }
}
