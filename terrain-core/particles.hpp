#pragma once

#include "player.hpp"

#include <array>
#include <cstdint>

namespace ag {
struct ParticleKey { float scale, rotation; std::uint8_t r, g, b, a; };
// A particle type (Game.exe 0x432cc0, built by 0x42ca60): keyframes at birth, at fraction t1 of the
// lifetime and at death, linearly interpolated (0x431710).
struct ParticleStyle {
    std::vector<std::string> sprites;      // one is chosen per particle
    bool additive{}, rotated{};            // type flags 0x02 and 0x08
    float gravity{}, drag{1}, t1{0.5f};
    std::array<ParticleKey,3> keys{};
};
struct Particle {
    unsigned style, sprite;
    float x, y, vx, vy, angle;
    int age, life;                         // ms
};
struct ParticleSystem {
    std::vector<ParticleStyle> styles;
    std::vector<Particle> live;
    void spawn(unsigned style, unsigned sprite, Point at, Point velocity, int life_ms, float angle);
    // 0x431f50, one 10 ms tick: age, then position += velocity, velocity.y += gravity, velocity *= drag.
    void step();
    // Each sprite is drawn centred on its particle, scaled, rotated and tinted.
    void draw(Image& target, Rect view, const LoadSprite& load) const;
};
}
