#pragma once

#include "player.hpp"

#include <cstdint>

namespace ag {
// Game.exe 0x437e60: dead zones with cubic catch-up; 0x438370: clamp to the MAP size centred on the
// origin. The port steps it on the 10 ms game tick. The 120 px movement lead is omitted.
struct FollowCamera {
    double x{}, y{};
    // Shake (camera +0x3c..+0x54): a fresh random offset each step, scaled by sin(left/total),
    // added to the view after the clamp so it never moves the stored camera.
    int shake_left{}, shake_total{};
    float shake_amplitude{};
    double shake_x{}, shake_y{};
    std::uint32_t shake_rng=1;
    void snap(Point target) { x=target.x; y=target.y; shake_left=0; shake_x=shake_y=0; }
    void follow(Point target);
    void shake(int steps, float amplitude) { shake_left=shake_total=steps; shake_amplitude=amplitude; }
};
// The hero's contact-box centre (0x410590): (x, y-65) for cat.ini's default body.
Point camera_target(const PlatformPlayer& player);
// A w x h view centred on the camera after the original clamp, plus any shake.
Rect camera_view(const FollowCamera& camera, int map_w, int map_h, int w, int h);
}
