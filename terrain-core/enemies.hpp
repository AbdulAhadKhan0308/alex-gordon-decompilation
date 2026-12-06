#pragma once

#include "player.hpp"
#include "collectibles.hpp"

#include <array>
#include <cstdint>

namespace ag {
// cWarrior kind 7 (Game.exe 0x44a530) with data/objects/turtle/turtle.ini.
struct TurtleConfig {
    std::array<Animation,4> idle;        // [sleep] is unused: the turtle has no watch distance
    Animation move;
    Rect body;
    float accel, max_velocity, damp, gravity, idle_damp;
    float damage, impulse; int impulse_ticks;
    float knock_x, knock_y;
    int drop_min, drop_delta, drop_angle0, drop_angle1;
};
struct Turtle {
    unsigned instance;
    Point position, velocity;
    float low, high;                     // patrol bounds from MAP 54 (0x44a7a0)
    int facing;                          // -1 left (the art's own direction), +1 right
    int state;                           // 3 idle, 4 walk, 16 stunned
    int timer, idle_time, first_idle;    // ms; MAP 140 and 53
    unsigned clip;                       // idle clip 1-3
    int phase, stunned_ticks;
    bool active=true;
};
struct Turtles {
    TurtleConfig config{};
    std::vector<Turtle> list;
    std::uint32_t rng=1;
    int rand15() { rng=rng*214013u+2531011u; return int((rng>>16)&0x7fff); }
};
struct TurtleContact {
    bool stomped{}, hurt{};
    int drops{};
    Point at{};
};

Turtles read_turtles(const Bytes& map_bytes, const Map& map, const Bytes& turtle_ini);
std::vector<std::string> turtle_sprite_keys(const Turtles& turtles);
// One 10 ms tick of patrol (0x44f080): idle 2 s, walk at 0.7 to the far bound, turn at walls and ledges.
void step_turtles(Turtles& turtles, const std::vector<Segment>& lines);
// Contact (0x440bf0): landing above 80% of the turtle's height stuns it and bounces Alex;
// any other overlap knocks Alex back and costs health.
TurtleContact touch_turtles(Turtles& turtles, PlatformPlayer& hero);
void draw_turtles(Image& target, Rect view, const Turtles& turtles, const CollectibleSpriteLookup& lookup);
}
