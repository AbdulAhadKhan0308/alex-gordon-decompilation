#pragma once

#include "terrain.hpp"

namespace ag {
struct Coin {
    unsigned instance;          // Zero-based MAP instance, in coins-layer order.
    float x, y;                 // World anchor.
    std::string sprite;
    int frames, offset_x, offset_y, duration_ticks;
    Rect body;                  // Contact box relative to the anchor, from bonus.ini.
    unsigned score;
    bool collected{};
};

struct CoinPickup { unsigned count{}, score{}; };

std::vector<Coin> read_coins(const Bytes& bytes, const Map& map, const Bytes& bonus_ini);
std::vector<std::string> coin_sprite_keys(const std::vector<Coin>& coins);

// Player-only, sampled world-space contact box; not the original swept movement solver.
CoinPickup collect_coins(std::vector<Coin>& coins, Rect player_world_box);

// Return a const Image& owned by the caller and stable until draw_coins returns.
using CoinSpriteLookup = std::function<std::reference_wrapper<const Image>(const std::string&)>;
// Port choice: one level clock (10 ms/tick), not an offscreen object scheduler.
void draw_coins(Image& target, Rect view, const std::vector<Coin>& coins,
                const CoinSpriteLookup& lookup, std::uint64_t elapsed_ticks = 0);
}
