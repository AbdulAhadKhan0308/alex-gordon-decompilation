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

enum class Action { stand, run, rise, fall };
struct Animation {
    std::string sprite;
    int frames, offset_x, offset_y, duration_ticks;
};
struct PlatformPlayer {
    Point position{}, velocity{};
    Rect body{};
    std::array<Animation,4> animations;
    Action action=Action::stand;
    int direction=0, jump_ticks=0, phase=0;
    bool grounded=true, face_left=false;
    const Animation& clip() const { return animations.at(static_cast<unsigned>(action)); }
};

Point read_player_spawn(const Bytes& bytes, const Map& map);
StandingPlayer standing_player(Point spawn, const std::vector<Segment>& lines, const Bytes& cat_ini);
PlatformPlayer platform_player(const StandingPlayer& start, const Bytes& cat_ini);
void respawn_player(PlatformPlayer& player, Point anchor);
void step_player(PlatformPlayer& player, const std::vector<Segment>& lines, int direction, bool jump_pressed);
void draw_player_frame(Image& target, Rect view, Point anchor, const Image& strip, int frames, int frame,
                       int offset_x, int offset_y, bool face_left);
void draw_standing_player(Image& target, Rect view, const StandingPlayer& player, const Image& strip);
}
