#pragma once

#include "player.hpp"

namespace ag {
// Game.exe 0x437e60: dead zones with cubic catch-up; 0x438370: clamp to the MAP size centred on the
// origin. The port steps it on the 10 ms game tick. The 120 px movement lead and screen shake are omitted.
struct FollowCamera {
    double x{}, y{};
    void snap(Point target) { x=target.x; y=target.y; }
    void follow(Point target);
};
// The hero's contact-box centre (0x410590): (x, y-65) for cat.ini's default body.
Point camera_target(const PlatformPlayer& player);
// A w x h view centred on the camera after the original clamp.
Rect camera_view(const FollowCamera& camera, int map_w, int map_h, int w, int h);
}
