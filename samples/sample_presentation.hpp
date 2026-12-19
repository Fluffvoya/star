#pragma once

#include "platform/window.hpp"

#include <SDL3/SDL.h>

#include <charconv>
#include <filesystem>
#include <iostream>
#include <span>
#include <stdexcept>
#include <string_view>

namespace star::sample {

struct PresentationOptions {
    std::string_view backend;
    unsigned frames = 0;
    bool check_input = false;
    std::filesystem::path screenshot;

    bool parse(std::string_view argument) {
        if (argument == "--d3d11" || argument == "--vulkan" || argument == "--d3d12") {
            if (!backend.empty()) {
                throw std::runtime_error("Select only one RHI");
            }
            backend = argument;
        } else if (argument.starts_with("--frames=")) {
            const auto value = argument.substr(9);
            const auto parsed = std::from_chars(value.data(), value.data() + value.size(), frames);
            if (parsed.ec != std::errc{} || parsed.ptr != value.data() + value.size() || frames == 0) {
                throw std::runtime_error("Frame limit must be a positive integer");
            }
        } else if (argument == "--check-input") {
            check_input = true;
        } else if (argument.starts_with("--screenshot=") && argument.size() > 13) {
            screenshot = argument.substr(13);
        } else {
            return false;
        }
        return true;
    }

    void validate(bool verify, bool demo = false) {
#if defined(STAR_PORTABLE_SAMPLES)
        if (!backend.empty() || !screenshot.empty() || check_input) {
            throw std::runtime_error("Native RHI selection and presentation checks require STAR_PORTABLE_SAMPLES=OFF");
        }
#endif
        if (verify && (check_input || !screenshot.empty())) {
            throw std::runtime_error("--verify does not open a window for input checks or screenshots");
        }
        if (check_input) {
            if (demo || (frames && frames < 12)) {
                throw std::runtime_error("--check-input requires at least 12 frames and cannot use --demo");
            }
            if (!frames) {
                frames = 12;
            }
        }
    }

    const std::filesystem::path *capturePath(unsigned presented) const {
        return !screenshot.empty() && presented == (frames ? frames - 1 : 0) ? &screenshot : nullptr;
    }
};

// Exercise the SDL event queue, Window translation, cooked bindings and normal game tick together.
class InputCheck {
  public:
    explicit InputCheck(float start_x) : m_start_x(start_x) {}

    std::span<const WindowEvent> poll(Window &window, unsigned frame) const {
        if (frame != press && frame != release) {
            static_cast<void>(window.pollEvents());
            return {};
        }
        SDL_Event event{};
        event.key.type = frame == press ? SDL_EVENT_KEY_DOWN : SDL_EVENT_KEY_UP;
        event.key.windowID = SDL_GetWindowID(static_cast<SDL_Window *>(window.getNativeHandle()));
        event.key.scancode = SDL_SCANCODE_D;
        event.key.down = frame == press;
        if (!SDL_PushEvent(&event)) {
            throw std::runtime_error("Cannot enqueue sample input");
        }
        // Ignore live keyboard, controller and focus changes during deterministic playback.
        const auto type = frame == press ? WindowEventType::KeyDown : WindowEventType::KeyUp;
        for (const auto &translated : window.pollEvents()) {
            if (translated.type == type && translated.code == SDL_SCANCODE_D && !translated.repeat) {
                return {&translated, 1};
            }
        }
        throw std::runtime_error("Sample window did not receive the scripted key event");
    }

    void verify(unsigned frame, float movement, float player_x) const {
        const bool held = frame >= press && frame < release;
        if (movement != (held ? 1.0F : 0.0F)) {
            throw std::runtime_error("Sample action did not track the D key");
        }
        if (frame == release) {
            if (!(player_x > m_start_x + 0.1F)) {
                throw std::runtime_error("Sample player did not move right");
            }
            std::cout << "Input check passed: D pressed and released, player x=" << m_start_x << " -> " << player_x
                      << '\n';
        }
    }

  private:
    static constexpr unsigned press = 1;
    static constexpr unsigned release = 9;
    float m_start_x;
};

} // namespace star::sample
