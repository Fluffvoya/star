#include "level.hpp"

#include "../sample_render.hpp"
#include "core/guid.hpp"

#include <array>
#include <cmath>
#include <fstream>
#include <system_error>

namespace star::sample::platformer {
namespace {

constexpr math::Vec2 player_half_size{0.30F, 0.36F};

physics2d::BodyHandle createPlayer(physics2d::PhysicsScene &world, math::Vec2 spawn) {
    physics2d::BodyDescriptor descriptor;
    descriptor.motion = physics2d::MotionType::Dynamic;
    descriptor.collider = physics2d::BoxCollider{player_half_size, {}, 0.0F};
    descriptor.position = spawn;
    descriptor.fixed_rotation = true;
    descriptor.continuous = true;
    descriptor.friction = 0.0F;
    return require(world.createBody(descriptor), "Cannot create the platformer player");
}

} // namespace

std::uint32_t tileId(char code) {
    switch (code) {
    case '#':
        return 1;
    case '=':
        return 2;
    case 'o':
        return 3;
    case 'G':
        return 4;
    default:
        return 0;
    }
}

Level Level::load(const std::filesystem::path &path) {
    std::ifstream stream(path);
    if (!stream) {
        throw std::runtime_error("Cannot open level: " + path.string());
    }
    return read(stream);
}

Level Level::read(std::istream &stream) {
    Level level;
    int spawn_count = 0;
    int goal_count = 0;
    for (std::string row; std::getline(stream, row);) {
        if (row.ends_with('\r')) {
            row.pop_back();
        }
        if (row.empty() || row.size() > 256 || level.rows.size() >= 128 ||
            (!level.rows.empty() && row.size() != level.rows.front().size())) {
            throw std::runtime_error("Invalid platformer map dimensions");
        }
        for (std::size_t x = 0; x < row.size(); ++x) {
            const math::Vec2 position{static_cast<float>(x) + 0.5F, -static_cast<float>(level.rows.size()) - 0.5F};
            if (row[x] == 'P') {
                level.spawn = position;
                ++spawn_count;
            } else if (row[x] == 'G') {
                level.goal = position;
                ++goal_count;
            } else if (row[x] != '.' && tileId(row[x]) == 0) {
                throw std::runtime_error("Unexpected platformer tile symbol");
            }
        }
        level.rows.push_back(std::move(row));
    }
    if (!stream.eof() || spawn_count != 1 || goal_count != 1) {
        throw std::runtime_error("A platformer map must have one P spawn and one G goal");
    }
    return level;
}

void Level::save(const std::filesystem::path &path) const {
    auto temporary = path;
    temporary += ".tmp-" + Guid::generate().toString();
    std::ofstream stream(temporary, std::ios::binary);
    for (const auto &row : rows) {
        stream << row << '\n';
    }
    stream.close();
    std::error_code error;
    if (stream) {
        std::filesystem::rename(temporary, path, error);
        if (!error) {
            return;
        }
    }
    std::filesystem::remove(temporary, error);
    throw std::runtime_error("Cannot save level: " + path.string());
}

math::Vec2 Level::size() const { return {static_cast<float>(rows.front().size()), static_cast<float>(rows.size())}; }

renderer::TileMap Level::makeTileMap(std::uint32_t atlas) const {
    renderer::TileMapDescriptor descriptor;
    descriptor.width = static_cast<std::uint32_t>(rows.front().size());
    descriptor.height = static_cast<std::uint32_t>(rows.size());
    for (std::uint32_t index = 0; index < 4; ++index) {
        const auto uv = require(renderer::atlasRegion(atlas_width, 8, {index * 8, 0, 8, 8}), "Invalid tile atlas");
        descriptor.palette.push_back({{uv, {1, 1, 1, 1}, atlas, 0}, index < 2});
    }
    auto map = require(renderer::TileMap::create(std::move(descriptor)), "Cannot create a tile map");
    for (std::uint32_t y = 0; y < rows.size(); ++y) {
        for (std::uint32_t x = 0; x < rows[y].size(); ++x) {
            if (!map.setTile(x, y, tileId(rows[y][x]))) {
                throw std::runtime_error("Cannot place tile");
            }
        }
    }
    return map;
}

Game Game::create(const Level &level, const renderer::TileMap &map) {
    auto world = require(physics2d::PhysicsScene::create({0.0F, -18.0F}), "Cannot create the platformer physics world");
    for (std::uint32_t y = 0; y < level.rows.size(); ++y) {
        std::uint32_t x = 0;
        while (x < level.rows[y].size()) {
            if (!map.isSolid(x, y)) {
                ++x;
                continue;
            }
            const auto first = x;
            while (x < level.rows[y].size() && map.isSolid(x, y)) {
                ++x;
            }
            const float half_width = static_cast<float>(x - first) * 0.5F;
            physics2d::BodyDescriptor descriptor;
            descriptor.collider = physics2d::BoxCollider{{half_width, 0.5F}, {}, 0.0F};
            descriptor.position = {static_cast<float>(first) + half_width, -static_cast<float>(y) - 0.5F};
            require(world.createBody(descriptor), "Cannot create a solid tile run");
        }
    }
    const auto player = createPlayer(world, level.spawn);
    return {std::move(world), player, level.spawn, level.goal, -level.size().y - 2.0F};
}

physics2d::BodyState Game::playerState() const {
    const auto state = world.readBody(player);
    if (!state) {
        throw std::runtime_error("The platformer player body is missing");
    }
    return *state;
}

bool Game::grounded() const {
    const auto position = playerState().position;
    for (const float offset : std::array{-0.2F, 0.2F}) {
        const auto hit = world.raycast(position + math::Vec2{offset, -player_half_size.y + 0.04F}, {0.0F, -0.10F},
                                       UINT32_MAX, player);
        if (hit && hit->normal.y >= 0.6F) {
            return true;
        }
    }
    return false;
}

bool Game::reachedGoal() const { return math::length(playerState().position - goal) < 0.7F; }

void Game::resetPlayer() {
    if (!world.destroyBody(player)) {
        throw std::runtime_error("Cannot reset the platformer player");
    }
    player = createPlayer(world, spawn);
}

void Game::tick(float movement, bool jump) {
    const auto state = playerState();
    const float vertical = jump && grounded() ? 8.0F : state.velocity.y;
    if (!world.setVelocity(player, {movement * 5.0F, vertical})) {
        throw std::runtime_error("Cannot update the platformer player");
    }
    static_cast<void>(world.step());
    if (playerState().position.y < death_plane) {
        resetPlayer();
    }
}

} // namespace star::sample::platformer
