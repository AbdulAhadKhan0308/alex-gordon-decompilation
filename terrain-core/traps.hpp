#pragma once

#include "enemies.hpp"

namespace ag {
struct Trap {
    enum Kind { drip, cone, spike, lava, icicle, rock, thorn, cactus } kind;
    Tile tile;
    Point velocity{};
    float gravity{};
    int range_x{}, range_y{}, warning{}, recharge{}, interval{}, shots{}, pause{};
    bool emitter() const { return shots!=0; }
};

struct MovingHazard {
    unsigned source;
    Point at, velocity;
    int age{};
    bool resting{}, kicked{};
    float angle{};
};

struct Traps {
    std::vector<Trap> sources;
    // Zero is ready, positive counts down a warning or firing sequence, negative is cooling down.
    std::vector<int> timers;
    std::vector<MovingHazard> moving;
    bool step(PlatformPlayer& player,Enemies& enemies,const std::vector<Segment>& lines);
    void draw(Image& out,Rect view,const LoadSprite& load) const;
};

Traps read_traps(const Bytes& bytes,const Map& map);
}
