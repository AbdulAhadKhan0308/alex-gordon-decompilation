#pragma once

#include "terrain.hpp"

namespace ag {
struct Point { float x, y; };
struct StandingPlayer {
    Point spawn, rest;
    std::size_t floor_index;
    std::string sprite;
    int frames, offset_x, offset_y;
};

enum class Action { stand, run, rise, fall, hurt, die, win };
struct Animation {
    std::string sprite;
    int frames, offset_x, offset_y, duration_ticks;
};
struct PlatformPlayer {
    Point position{}, velocity{};
    Rect body{};
    std::array<Animation,7> animations;  // cat.ini stand, run, jump_up, jump_down, damage, die, win
    Action action=Action::stand;
    int direction=0, jump_ticks=0, phase=0;
    bool grounded=true, face_left=false;
    int boost_ticks=0, boost_total=0;     // stomp rebound thrust (0x41bed0)
    float boost_power=0;
    int invulnerable=0, blink=0, hurt_ticks=0;
    bool dying=false, winning=false, cheering=false, finished=false;
    const Animation& clip() const { return animations.at(static_cast<unsigned>(action)); }
    // 0x4146f0: while invulnerable the sprite is hidden whenever the blink phase is >= 0.
    bool visible() const { return invulnerable<=0 || blink<0; }
};

Point read_player_spawn(const Bytes& bytes, const Map& map);
StandingPlayer standing_player(Point spawn, const std::vector<Segment>& lines, const Bytes& cat_ini);
PlatformPlayer platform_player(const StandingPlayer& start, const Bytes& cat_ini);
void respawn_player(PlatformPlayer& player, Point anchor);
void step_player(PlatformPlayer& player, const std::vector<Segment>& lines, int direction, bool jump_pressed);
// Sweeps a box through the WRF lines (solid and one-way) and slides along what it hits. Returns grounded.
bool move_body(Point& position, Point& velocity, Rect body, const std::vector<Segment>& lines);
// Hero take-hit (0x41d250): knockback, 100 ticks of blinking invulnerability and the [damage] pose.
// Returns false when the hit is ignored (already invulnerable, dying or winning).
bool hit_player(PlatformPlayer& player, Point knockback);
// Stomp rebound (0x41bed0): an upward impulse plus a thrust that fades over `ticks`.
void bounce_player(PlatformPlayer& player, float impulse, int ticks);
void draw_player_frame(Image& target, Rect view, Point anchor, const Image& strip, int frames, int frame,
                       int offset_x, int offset_y, bool face_left, int opacity=255);
void draw_standing_player(Image& target, Rect view, const StandingPlayer& player, const Image& strip);
}
