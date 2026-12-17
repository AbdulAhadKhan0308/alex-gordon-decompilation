#pragma once

#include "camera.hpp"
#include "checkpoints.hpp"
#include "collectibles.hpp"
#include "enemies.hpp"
#include "exit.hpp"
#include "platforms.hpp"
#include "scenery.hpp"
#include "traps.hpp"

#include <cstdint>

namespace ag {
struct Secret { Rect area; bool found{}; };
struct Guide { Point anchor; std::string message; bool greeted{}; };
struct Objective {
    int seconds{};
    unsigned required{};
    std::vector<Secret> secrets;
    unsigned found{};
    int notice_ticks{};
};

// Merge tick events within a render batch so a short contact isn't lost between frames.
struct SoundCues {
    enum Key { jump, double_jump, land, splash, boost, low_air, refill, swim, hit, death, win, checkpoint,
               secret, small_coin, big_coin, treasure, star, life, heart, freeze, sleep, lava, ice, box,
               stomp, pad, flag, opening, opened, rope, guide, count };
    static_assert(count<=32);
    static const std::array<std::string,count> files;
    std::uint32_t mask{};
    void add(Key event) { mask|=1u<<event; }
};
// The Play-mode level: everything one 10 ms tick can change. Copy it to keep a restart point.
struct Game {
    Point spawn{};
    std::vector<Segment> lines;
    int map_w{}, map_h{};
    PlatformPlayer hero;
    Water water;
    std::vector<Climb> climbs;
    Platforms platforms;
    Traps traps;
    LevelCollectibles loot;
    Checkpoints checkpoints;
    Scenery scenery;
    FollowCamera camera;
    Enemies enemies;
    LevelExit exit;
    Objective goal;
    std::vector<Guide> guides;
    Animation guide_idle{}, guide_talk{};
    int hint=-1;
    std::vector<Rect> fall_zones;
    std::vector<Tile> hazards;
    bool lava{};
    int freeze_ticks{}, sleep_ticks{}, lava_ticks{}, ice_ticks{};
    // A fresh level shows "x3" lives and four hearts (footage 2:53; hero reset 0x412310 sets health 4.0).
    int lives{3}, health{4};
    enum Outcome { playing, complete, game_over, failed } outcome{playing};
    int outcome_ticks{};
    int down_ticks{};       // ticks since the [die] animation ended
    std::uint64_t ticks{};
    int elapsed_ticks() const { return int(ticks-outcome_ticks); }
};

struct MapStop {
    int area, stage, x, y;
    bool bonus;
    int star_cost;
    std::string hint;
};
struct WorldRoute {
    std::vector<MapStop> stops;
    std::vector<int> dots;
};
WorldRoute world_route(const Bytes& world);
Game open_game(const Bytes& map_bytes, const Map& map, std::vector<Segment> lines, const LoadData& load);
std::vector<std::string> game_sprite_keys(const Game& game);
// Player, turtles and their contacts, camera, Lucky, coins, the exit and scenery, then death and respawn.
SoundCues step_game(Game& game, Controls input);
inline SoundCues step_game(Game& game, int direction, bool jump) { return step_game(game,{direction,0,jump}); }
// The manual Respawn button (a port affordance): ignored while dying, winning or after the outcome.
void respawn_at_checkpoint(Game& game);
// Persist only durable level progress. Transient physics resumes at the saved checkpoint.
std::vector<int> save_progress(const Game& start, const Game& game);
void restore_progress(Game& start, Game& game, const std::vector<int>& saved);
void draw_game(Image& target, Rect view, Game& game, const LoadSprite& load);
}
