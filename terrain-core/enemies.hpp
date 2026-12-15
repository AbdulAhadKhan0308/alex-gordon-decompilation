#pragma once

#include "player.hpp"
#include "collectibles.hpp"

#include <array>
#include <cstdint>
#include <map>

namespace ag {
enum class Species { dog, panda, hiena, archer, hippo, beaver, hedgehog, turtle, leopard,
                     fish, shark, bird, jumping_fish, diving_bird, mine, carrier, free_bird, passing_fish };
struct EnemyConfig {
    std::array<Animation,4> idle;
    Animation move;
    Animation run;
    Animation loaded;
    std::string cargo;
    Rect body{};
    float accel{}, max_velocity{}, damp{}, gravity{}, idle_damp{};
    float run_distance{}, run_accel{}, run_damp{}, run_speed{};
    float damage{}, impulse{};
    int impulse_ticks{};
    float knock_x{}, knock_y{};
    int drop_min{}, drop_delta{}, drop_angle0{}, drop_angle1{};
};
struct Enemy {
    unsigned instance;
    Species kind{Species::turtle};
    Point position, velocity;
    Point origin{}, excursion{};
    float low, high;                     // patrol bounds from MAP 54 (0x44a7a0)
    int facing;                          // -1 left (the art's own direction), +1 right
    int state;                           // 3 idle, 4 walk, 16 stunned
    int timer, idle_time, first_idle;    // ms; MAP 140 and 53
    unsigned clip;                       // idle clip 1-3
    int phase, stunned_ticks;
    bool active=true;
    bool chasing{};
    Point drop{};
    int fall_ticks{}, reload{};
};
struct Enemies {
    std::map<Species,EnemyConfig> configs;
    std::vector<Enemy> list;
    std::uint32_t rng=1;
    int rand15() { rng=rng*214013u+2531011u; return int((rng>>16)&0x7fff); }
};
struct EnemyContact {
    int damage{}, drops{}, angle0{}, angle1{};
    Point at{};
};

Enemies read_enemies(const Bytes& map_bytes, const Map& map, const LoadData& load);
std::vector<std::string> enemy_sprite_keys(const Enemies& enemies);
void step_enemies(Enemies& enemies, const std::vector<Segment>& lines, const PlatformPlayer& hero);
bool knock_down_enemies(Enemies& enemies, Rect area);
EnemyContact touch_enemies(Enemies& enemies, PlatformPlayer& hero, bool boosting);
void draw_enemies(Image& target, Rect view, const Enemies& enemies, const CollectibleSpriteLookup& lookup);
}
