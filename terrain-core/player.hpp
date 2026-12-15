#pragma once

#include "terrain.hpp"
#include <optional>

namespace ag {
struct Point { float x, y; };
struct StandingPlayer {
    Point spawn, rest;
    std::size_t floor_index;
    std::string sprite;
    int frames, offset_x, offset_y;
};

enum class Action { stand, run, rise, fall, hurt, die, win, swim, swim_boost, swim_idle_in, swim_idle,
                    vertical, horizontal, slide, ladder, tunnel, somersault, walk, count };
struct Controls {
    int x{}, y{};  // -1/0/1 per axis; down is positive
    bool jump{}, boost{};
};
struct Water {
    std::optional<float> surface;
    std::vector<Rect> springs;
    bool submerged{};
};
struct Climb {
    Action pose;
    Point start, end;
    std::vector<Tile> pieces;
    bool vertical() const { return pose==Action::vertical || pose==Action::ladder || pose==Action::tunnel; }
    float height(float x) const { return start.y+(end.y-start.y)*(x-start.x)/(end.x-start.x); }
    float sag(float grip_x) const;
};
std::vector<Climb> read_climbs(const Bytes& bytes, const Map& map, const std::vector<Segment>& lines);
struct Animation {
    std::string sprite;
    int frames, offset_x, offset_y, duration_ticks;
};
struct PlatformPlayer {
    Point position{}, velocity{};
    Rect body{}, standing_body{}, swim_body{};
    std::array<Animation,static_cast<unsigned>(Action::count)> animations;
    Action action=Action::stand;
    int direction=0, jump_ticks=0, phase=0;
    bool air_jump=false, rolling=false;
    bool ice_boots=false;
    bool grounded=true, face_left=false;
    int boost_ticks=0, boost_total=0;     // stomp rebound thrust (0x41bed0)
    float boost_power=0, boost_x=0;
    int rotator=-1;
    bool sneaking=false;
    int invulnerable=0, blink=0, hurt_ticks=0;
    bool dying=false, winning=false, cheering=false, finished=false;
    static constexpr int full_air=4000;
    int air=full_air, idle_ticks{};
    bool swimming=false;
    int grip=-1, release_ticks=0;
    float swing{}, swing_speed{};
    const Animation& clip() const { return animations.at(static_cast<unsigned>(action)); }
    // 0x4146f0: while invulnerable the sprite is hidden whenever the blink phase is >= 0.
    bool visible() const { return invulnerable<=0 || blink<0; }
};

Point read_player_spawn(const Bytes& bytes, const Map& map);
StandingPlayer standing_player(Point spawn, const std::vector<Segment>& lines, const Bytes& cat_ini);
PlatformPlayer platform_player(const StandingPlayer& start, const Bytes& cat_ini);
void respawn_player(PlatformPlayer& player, Point anchor);
void step_player(PlatformPlayer& player, const std::vector<Segment>& lines, Controls input, const Water& water,
                 const std::vector<Climb>& climbs={});
void draw_climbs(Image& target, Rect view, const std::vector<Climb>& climbs, const PlatformPlayer& player,
                 const LoadSprite& load);
inline void step_player(PlatformPlayer& player, const std::vector<Segment>& lines, int direction, bool jump_pressed) {
    step_player(player,lines,{direction,0,jump_pressed},{});
}
// Sweeps a box through the WRF lines (solid and one-way) and slides along what it hits. Returns grounded.
bool move_body(Point& position, Point& velocity, Rect body, const std::vector<Segment>& lines,
               bool descend=false);
// Hero take-hit (0x41d250): knockback, 100 ticks of blinking invulnerability and the [damage] pose.
// Returns false when the hit is ignored (already invulnerable, dying or winning).
bool hit_player(PlatformPlayer& player, Point knockback);
// Stomp rebound (0x41bed0): an upward impulse plus a thrust that fades over `ticks`.
void bounce_player(PlatformPlayer& player, float impulse, int ticks);
void draw_player_frame(Image& target, Rect view, Point anchor, const Image& strip, int frames, int frame,
                       int offset_x, int offset_y, bool face_left, int opacity=255);
void draw_standing_player(Image& target, Rect view, const StandingPlayer& player, const Image& strip);
}
