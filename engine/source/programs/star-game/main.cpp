#include "../module_schema.hpp"
#include "asset/asset_manager.hpp"
#include "asset/game_manifest.hpp"
#include "core/config.hpp"
#include "core/log.hpp"
#include "native_scene.hpp"
#include "platform/platform.hpp"
#include "renderer/forward_renderer.hpp"
#include "scene/scene_archive.hpp"
#include "scene/static_render_snapshot.hpp"
#include "scene/world.hpp"
#include "static_game_modules.hpp"

#include <SDL3/SDL_filesystem.h>
#include <SDL3/SDL_video.h>

#include <algorithm>
#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <format>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <thread>

#if defined(_WIN32)
// clang-format off
#include <windows.h>
#include <dbghelp.h>
// clang-format on
#else
#include <execinfo.h>
#include <fcntl.h>
#include <signal.h>
#include <sys/utsname.h>
#include <unistd.h>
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
#else
struct CrashContext {
    std::string path;
    std::string log_path;
    std::string system;
};
CrashContext crash;

void writeCrashReport(int number) {
    const int file = open(crash.path.c_str(), O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC, 0600);
    if (file >= 0) {
        const auto append = [file](const char *text, std::size_t length) {
            while (length > 0) {
                const auto count = write(file, text, length);
                if (count <= 0) {
                    break;
                }
                text += count;
                length -= static_cast<std::size_t>(count);
            }
        };
        append(crash.system.data(), crash.system.size());
        const char digits[] = {static_cast<char>('0' + number / 10), static_cast<char>('0' + number % 10)};
        append(digits, sizeof(digits));
        constexpr char tail[] = "\nLog tail\n";
        append(tail, sizeof(tail) - 1);
        const int source = open(crash.log_path.c_str(), O_RDONLY | O_CLOEXEC | O_NONBLOCK);
        if (source >= 0) {
            char buffer[4096];
            const auto end = lseek(source, 0, SEEK_END);
            if (end > 0) {
                const auto count = pread(source, buffer, sizeof(buffer), end > 4096 ? end - 4096 : 0);
                if (count > 0) {
                    append(buffer, static_cast<std::size_t>(count));
                }
            }
            close(source);
        }
        // Persist the diagnostic before attempting best-effort unwinding.
        constexpr char stack[] = "\nStack\n";
        append(stack, sizeof(stack) - 1);
        void *frames[64];
        const int count = backtrace(frames, 64);
        if (count > 0) {
            backtrace_symbols_fd(frames, count, file);
        }
        close(file);
    }
    // SA_RESETHAND restored the default disposition. Preserve the terminating signal.
    raise(number);
}

void installCrashReport(const fs::path &logs) {
    struct utsname info{};
    crash.path = (logs / ("crash-" + Guid::generate().toString() + ".txt")).string();
    crash.log_path = (logs / "game.log").string();
    crash.system = uname(&info) == 0 ? std::format("{} {} {}\nSignal ", info.sysname, info.release, info.machine)
                                     : "Unknown system\nSignal ";
    void *frame[1];
    static_cast<void>(backtrace(frame, 1));
    struct sigaction action{};
    action.sa_handler = writeCrashReport;
    action.sa_flags = SA_RESETHAND;
    sigemptyset(&action.sa_mask);
    for (int number : {SIGABRT, SIGBUS, SIGFPE, SIGILL, SIGSEGV}) {
        if (sigaction(number, &action, nullptr) != 0) {
            throw std::runtime_error("Cannot install the crash report handler");
        }
    }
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

void presentForward(Window &window, renderer::ForwardRenderer &renderer) {
    if (!renderer.render()) {
        throw std::runtime_error("Cannot render the packaged scene");
    }
    auto image = renderer.capture();
    if (!image) {
        throw std::runtime_error("Cannot capture the packaged scene");
    }
    auto *native = static_cast<SDL_Window *>(window.getNativeHandle());
    auto *target = SDL_GetWindowSurface(native);
    const auto width = static_cast<int>(image->width);
    std::unique_ptr<SDL_Surface, decltype(&SDL_DestroySurface)> source(
        SDL_CreateSurfaceFrom(width, static_cast<int>(image->height), SDL_PIXELFORMAT_RGBA32, image->rgba.data(),
                              width * 4),
        SDL_DestroySurface);
    if (!target || !source || !SDL_SetSurfaceBlendMode(source.get(), SDL_BLENDMODE_NONE) ||
        !SDL_BlitSurfaceScaled(source.get(), nullptr, target, nullptr, SDL_SCALEMODE_LINEAR) ||
        !SDL_UpdateWindowSurface(native)) {
        throw std::runtime_error(SDL_GetError());
    }
}

int runGame(bool verify, [[maybe_unused]] bool console, bool verify_render, bool native) {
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
#if defined(__APPLE__)
    const auto logs = user.parent_path().parent_path() / "Logs" / user.filename();
#elif defined(_WIN32)
    const auto logs = user / "Logs";
#else
    const auto logs = user / "logs";
#endif
    fs::create_directories(user);
    fs::create_directories(logs);
    if (!log::setFileSink(logs / "game.log")) {
        throw std::runtime_error("Cannot open the user log");
    }
#if defined(_WIN32)
    dump_path = logs / ("crash-" + Guid::generate().toString() + ".dmp");
    SetUnhandledExceptionFilter(writeCrashDump);
#else
    installCrashReport(logs);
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
    if (!bytes) {
        throw std::runtime_error("Cannot read the startup scene");
    }
    const auto loaded = loadSceneBinary(world, bytes->getBytes(), serialization::LoadPolicy::Strict);
    if (!loaded || !world.beginPlay()) {
        throw std::runtime_error("Cannot start the cooked scene");
    }
    log::info(game_log, "Started {}", name);
#if defined(STAR_TEST_CRASH_DUMP)
#if defined(_WIN32)
    SetErrorMode(SEM_FAILCRITICALERRORS | SEM_NOGPFAULTERRORBOX);
    RaiseException(0xe0425354, EXCEPTION_NONCONTINUABLE, 0, nullptr);
#else
    log::flush();
    std::abort();
#endif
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
        std::unique_ptr<renderer::ForwardRenderer> forward;
        std::unique_ptr<game::NativeScene> native_scene;
        while (!(*window)->shouldClose()) {
            static_cast<void>((*window)->pollEvents());
            const auto now = std::chrono::steady_clock::now();
            if (!world.tick(std::min(std::chrono::duration<float>(now - previous).count(), 0.25F))) {
                throw std::runtime_error("Cooked scene tick failed");
            }
            previous = now;
            auto snapshot = extractStaticRenderSnapshot(*loaded->scene, assets);
            if (!snapshot) {
                throw std::runtime_error("Cannot extract the packaged scene");
            }
            if (!snapshot->model.parts.empty()) {
                if (!forward && !native) {
                    auto initialized = renderer::ForwardRenderer::create(
                        *snapshot, {.shader_directory = {}, .shader_mounts = &mounts});
                    if (!initialized) {
                        if ((initialized.error().code != renderer::ForwardRenderErrorCode::Unsupported &&
                             initialized.error().code != renderer::ForwardRenderErrorCode::DeviceUnavailable) ||
                            !mounts.find(native_scene_shaders.front().guid)) {
                            throw std::runtime_error(initialized.error().message);
                        }
                        native = true;
                    } else {
                        forward = std::move(*initialized);
                        log::info(game_log, "Prewarmed packaged forward pipelines on {}", forward->getDeviceName());
                    }
                }
                if (native) {
                    if (!native_scene) {
                        native_scene = std::make_unique<game::NativeScene>(**window, mounts, *snapshot);
                        log::info(game_log, "Prewarmed {} native pipelines on {}", native_scene->pipelineCount(),
                                  native_scene->deviceName());
                    }
                    native_scene->present(**window, *snapshot);
                } else {
                    if ((!snapshot->cameras.empty() && !forward->setCamera(snapshot->cameras.front())) ||
                        !forward->setLights(snapshot->point_lights,
                                            snapshot->directional_light ? &*snapshot->directional_light : nullptr)) {
                        throw std::runtime_error("Cannot update the packaged camera or lights");
                    }
                    presentForward(**window, *forward);
                }
            }
            if (verify_render) {
                if (!forward && !native_scene) {
                    throw std::runtime_error("Render verification requires a mesh");
                }
                break;
            }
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
    if (argc == 3 && std::string_view(argv[1]) == "--check-modules") {
        try {
            const std::string_view path(argv[2]);
            std::ifstream input(
                fs::path(std::u8string_view(reinterpret_cast<const char8_t *>(path.data()), path.size())),
                std::ios::binary);
            if (!input) {
                return 1;
            }
            for (std::size_t i = 0; i < static_game_modules.size(); ++i) {
                const auto *module = static_game_modules[i]();
                const auto expected = tool::moduleSchema(module, static_game_revisions[i]);
                std::string actual(expected.size(), 'X');
                if (!input.read(actual.data(), static_cast<std::streamsize>(actual.size())) || actual != expected) {
                    std::cerr << "Shipping module mismatch at " << module->name << '\n';
                    return 1;
                }
            }
            return input.peek() == std::char_traits<char>::eof() && !input.bad() ? 0 : 1;
        } catch (...) {
            return 1;
        }
    }
    bool verify = false;
    bool verify_render = false;
    bool console = false;
#if defined(__APPLE__)
    bool native = true;
#else
    bool native = false;
#endif
    for (int i = 1; i < argc; ++i) {
        const std::string_view option(argv[i]);
        if (option == "--verify-render" && !verify_render && !verify) {
            verify_render = true;
#if defined(_WIN32)
        } else if (option == "--d3d12" && !native) {
            native = true;
#endif
        } else if (option == "--verify" && !verify && !verify_render) {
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
        return runGame(verify, console, verify_render, native);
    } catch (const std::exception &error) {
        log::error(game_log, "{}", error.what());
        return 1;
    }
}
