#pragma once

#include "player.hpp"
#include <random>

namespace ag {
struct Lucky {
    Point anchor;
    unsigned clip{}; // Sleep, wake, then six idle clips.
    int phase{};
};

struct Checkpoints {
    std::vector<Lucky> markers;
    std::array<Animation,8> animations;
    Rect body{};
    unsigned current{}; // One-based marker in layer order, zero before first contact.
    std::minstd_rand idle_rng;

    void step(const PlatformPlayer& player);
    Point respawn_anchor(Point start) const;
};

Checkpoints read_checkpoints(const Bytes& bytes, const Map& map, const Bytes& checkpoint_ini);
}
