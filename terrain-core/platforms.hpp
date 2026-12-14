#pragma once

#include "player.hpp"

namespace ag {
struct Platform {
    enum Kind { lift, spring, falling, fragile, single_use } kind;
    Tile tile;
    Point origin{}, travel{}, impulse{};
    float width{}, stretch{}, thrust{}, inset{};
    std::vector<Segment> surfaces;
    int period{}, pause{}, offset{}, timer{};
    float top() const { return tile.y+tile.oy+inset; }
    bool broken() const { return (kind==fragile || kind==single_use) && timer>=period; }
};

struct Platforms {
    std::vector<Platform> items;
    int rider=-1;
    // Append one-way surfaces to the collision set for this tick and carry an existing rider.
    void advance(PlatformPlayer& hero, std::vector<Segment>& lines, std::uint64_t tick);
    void land(PlatformPlayer& hero, float previous_y);
    void draw(Image& target, Rect view, const LoadSprite& load) const;
};

Platforms read_platforms(const Bytes& bytes, const Map& map, std::vector<Segment>& lines);
}
