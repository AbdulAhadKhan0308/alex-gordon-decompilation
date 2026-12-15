#pragma once

#include "particles.hpp"

#include <map>

namespace ag {
struct Platform {
    enum Kind { lift, spring, falling, fragile, single_use, crate, barrel, rotator } kind;
    Tile tile;
    Point origin{}, travel{}, impulse{}, velocity{};
    float width{}, stretch{}, thrust{}, inset{}, rotation_speed{};
    std::vector<Segment> surfaces;
    int period{}, pause{}, offset{}, timer{};
    float top() const { return tile.y+tile.oy+inset; }
    float left() const { return tile.x+tile.ox+(kind==crate ? (tile.width-width)/2 : 0); }
    float right() const { return left()+(kind==crate ? width : tile.width); }
    bool broken() const { return (kind==fragile || kind==single_use || kind==crate || kind==barrel) && timer>=period; }
    bool persistent(int version) const { return (kind==fragile && version>=2) || (kind==crate && version>=3); }
};

struct Press {
    float left, right, base, travel;
    int fall, hold, rise, offset;
    float extension(std::uint64_t tick) const;
};

struct Platforms {
    std::vector<Platform> items;
    std::vector<Tile> rotator_backs;
    std::map<unsigned,Press> presses;
    ParticleSystem debris;
    int rider=-1;
    Platforms();
    // Append collision faces for one tick, carry a passenger and report a press closing on the player.
    bool advance(PlatformPlayer& hero, std::vector<Segment>& lines, std::uint64_t tick, Controls& input);
    std::optional<Point> land(PlatformPlayer& hero, float previous_y);
    void draw(Image& target, Rect view, const LoadSprite& load) const;
    void draw_rotators(Image& target, Rect view, const LoadSprite& load) const;
};

Platforms read_platforms(const Bytes& bytes, const Map& map, std::vector<Segment>& lines);
}
