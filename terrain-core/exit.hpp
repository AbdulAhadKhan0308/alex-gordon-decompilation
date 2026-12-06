#pragma once

#include "particles.hpp"
#include "player.hpp"
#include "scenery.hpp"

#include <cstdint>

namespace ag {
// cEntrance (type 1105, Game.exe 0x460330) and cEntranceFlag (1106, 0x40df40), data/objects/entrance/entrance.ini.
struct LevelExit {
    bool present{};
    Rect door{};                                 // world quad: anchor + MAP offset, MAP size
    std::string door_sprite, plate, eye, crystal, gate, blink;
    Point plate_at{}, eye0{}, eye1{}, crystal_at{}, gate_at{};   // relative to the door quad's top-left
    float radius{};
    bool has_flag{};
    Rect pole{};                                 // flagstick quad; the cloth climbs it
    Animation flag{};
    int state{};                                 // 0 idle, 1 flag rising, 2 door dissolving, 3 crystal gate
    Point look{};                                // pupil offset shared by both eyes
    int flag_ms{}, flag_phase{};
    bool flag_shown{};
    // 0x460970 / 0x470410: the door image as a 32 x 32 grid of cells on a jittered mesh. Occupied cells
    // (average alpha >= 1) are released top-down in random columns, five per tick, and fade over 250 ms.
    static constexpr int grid=32;
    std::vector<std::uint8_t> occupied, released;
    std::vector<int> cell_life;                  // ms left while fading
    std::vector<int> column_next;                // next row to release in each column
    std::vector<std::uint16_t> owner;            // door pixel -> cell under the jittered mesh
    int art_w{}, art_h{}, cells_total{}, cells_left{};
    ParticleSystem own, level;                   // the door's system (rays, sparkles) and the level's
    int sparkle_credit{}, dust_ticks{};
    std::int64_t gate_ms{};
    int sheen_ms{}, sheen_wait{};
    int hero_stage{};                            // 0 playing, 1 waiting for the gate, 2 victory, 3 fading out
    int outro{};
    bool complete{};
    std::uint32_t rng=1;
};

LevelExit read_exit(const Bytes& map_bytes, const Map& map, const Bytes& entrance_ini);
// Builds the dissolve grid from the door art's alpha (the original does this when the level loads).
void use_door_art(LevelExit& exit, const Image& door);
std::vector<std::string> exit_sprite_keys(const LevelExit& exit);
// One 10 ms tick: pupils follow Alex, contact raises the flag (1 s), the door dissolves (about 1.8 s),
// the crystal gate appears, Alex waves ([win]) and fades out over 150 ticks, then the level is complete.
void step_exit(LevelExit& exit, PlatformPlayer& hero);
int hero_opacity(const LevelExit& exit);
// Draws the door (1105) or the flag and its pole (1106) in place of that scenery quad.
void draw_exit(Image& target, Rect layer_view, const SceneryQuad& quad, const LevelExit& exit, const LoadSprite& load);
}
