#pragma once

#include "player.hpp"

#include <cstdint>

namespace ag {
struct Collectible {
    unsigned instance;          // Zero-based MAP instance, in coins-layer order.
    float x, y;                 // World anchor.
    std::string sprite;
    int frames, offset_x, offset_y, duration_ticks;
    Rect body;                  // Contact box relative to the anchor, from bonus.ini.
    unsigned score;
    enum Kind { coin, treasure, extra_life, heart, star, freeze, sleep, lava_boots, ice_boots } kind{coin};
    unsigned star_bit{};        // Zero for coins, or 1 << slot (MAP property 157).
    bool collected{};
    bool loose{};               // Enemy and crate drops do not count toward the placed tally.
    bool settled{};
    float vx{}, vy{};
    int age{};
};

struct LevelCollectibles {
    std::vector<Collectible> items;
    unsigned total_coins{}, star_slots{}, total_treasure{}, treasure_value{};
    unsigned coins{}, stars{}, score{}, treasure{};
    std::vector<Collectible> drop_styles;
    struct Pickups {
        int hearts{}, lives{};
        bool freeze{}, sleep{}, lava{}, ice{}, star{}, valuable{};
        unsigned coin_value{};
    };
    Pickups collect(Rect player_world_box);
    // [drop_item] (turtle.ini): `count` coins fanned between angles a0 and a1 degrees (0 = right, 90 = up).
    void drop(Point at, int count, int a0, int a1, std::uint32_t& rng);
    // Loose items fall under gravity and settle on WRF lines.
    void step_loose(const std::vector<Segment>& lines);
};

LevelCollectibles read_collectibles(const Bytes& bytes, const Map& map, const Bytes& bonus_ini);
// Return a const Image& owned by the caller and stable until drawing finishes.
using CollectibleSpriteLookup = std::function<std::reference_wrapper<const Image>(const std::string&)>;
// Port choice: one level clock (10 ms/tick), not an offscreen object scheduler.
void draw_collectibles(Image& target, Rect view, const LevelCollectibles& level,
                       const CollectibleSpriteLookup& lookup, std::uint64_t elapsed_ticks = 0);
}
