#pragma once

#include "camera.hpp"
#include "checkpoints.hpp"
#include "collectibles.hpp"
#include "enemies.hpp"
#include "exit.hpp"
#include "scenery.hpp"

#include <cstdint>

namespace ag {
// The Play-mode level: everything one 10 ms tick can change. Copy it to keep a restart point.
struct Game {
    Point spawn{};
    std::vector<Segment> lines;
    int map_w{}, map_h{};
    PlatformPlayer hero;
    Water water;
    std::vector<Climb> climbs;
    LevelCollectibles loot;
    Checkpoints checkpoints;
    Scenery scenery;
    FollowCamera camera;
    Turtles turtles;
    LevelExit exit;
    // A fresh level shows "x3" lives and four hearts (footage 2:53; hero reset 0x412310 sets health 4.0).
    int lives{3}, health{4};
    enum Outcome { playing, complete, game_over } outcome{playing};
    int outcome_ticks{};
    int down_ticks{};       // ticks since the [die] animation ended
    std::uint64_t ticks{};
    int elapsed_ticks() const { return int(ticks-outcome_ticks); }
};

struct GameFiles { Bytes cat, bonus, checkpoint, turtle, entrance; };
std::vector<std::string> campaign_stages(const Bytes& world);
Game open_game(const Bytes& map_bytes, const Map& map, std::vector<Segment> lines, const GameFiles& files);
std::vector<std::string> game_sprite_keys(const Game& game);
// Player, turtles and their contacts, camera, Lucky, coins, the exit and scenery, then death and respawn.
void step_game(Game& game, Controls input);
inline void step_game(Game& game, int direction, bool jump) { step_game(game,{direction,0,jump}); }
// The manual Respawn button (a port affordance): ignored while dying, winning or after the outcome.
void respawn_at_checkpoint(Game& game);
// Persist only durable level progress. Transient physics resumes at the saved checkpoint.
std::vector<int> save_progress(const Game& start, const Game& game);
void restore_progress(Game& start, Game& game, const std::vector<int>& saved);
void draw_game(Image& target, Rect view, Game& game, const LoadSprite& load);
}
