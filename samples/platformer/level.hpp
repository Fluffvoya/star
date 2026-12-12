#pragma once

#include "physics/physics_scene_2d.hpp"
#include "renderer/tile_map.hpp"

#include <filesystem>
#include <iosfwd>
#include <string>
#include <vector>

namespace star::sample::platformer {

inline constexpr std::uint32_t atlas_width = 56;

struct Level {
    std::vector<std::string> rows;
    math::Vec2 spawn;
    math::Vec2 goal;

    [[nodiscard]] static Level load(const std::filesystem::path &path);
    [[nodiscard]] static Level read(std::istream &stream);
    void save(const std::filesystem::path &path) const;
    [[nodiscard]] math::Vec2 size() const;
    [[nodiscard]] renderer::TileMap makeTileMap(std::uint32_t atlas) const;
};

[[nodiscard]] std::uint32_t tileId(char code);

struct Game {
    physics2d::PhysicsScene world;
    physics2d::BodyHandle player;
    math::Vec2 spawn;
    math::Vec2 goal;
    float death_plane;

    [[nodiscard]] static Game create(const Level &level, const renderer::TileMap &map);
    [[nodiscard]] physics2d::BodyState playerState() const;
    [[nodiscard]] bool grounded() const;
    [[nodiscard]] bool reachedGoal() const;
    void resetPlayer();
    void tick(float movement, bool jump);
};

} // namespace star::sample::platformer
