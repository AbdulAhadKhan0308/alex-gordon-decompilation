#include "camera.hpp"

#include <algorithm>
#include <cmath>
#include <stdexcept>

namespace ag {
namespace {
// Inside `dead` the camera holds; up to `reach` it closes (gap-dead)^3/scale^2; beyond it jumps to `far`.
void axis(double& camera, double target, double dead, double reach, double scale, double far) {
    double gap=target-camera, size=std::abs(gap), sign=gap<0 ? -1 : 1;
    if (size<=dead) return;
    if (size>reach) camera=target-sign*far;
    else camera+=sign*std::pow(size-dead,3)/(scale*scale);
}
}

void FollowCamera::follow(Point target) {
    axis(x,target.x,30,130,100,130);
    axis(y,target.y,80,160,80,80);
    shake_x=shake_y=0;
    if (shake_left>0 && shake_total>0) {
        --shake_left;
        double envelope=std::sin(double(shake_left)/shake_total)*shake_amplitude;
        auto unit=[&] { shake_rng=shake_rng*214013u+2531011u; return int((shake_rng>>16)&0x7fff)/16383.5-1; };
        shake_x=unit()*envelope;
        shake_y=unit()*envelope;
    }
}

Point camera_target(const PlatformPlayer& p) {
    return {p.position.x+p.body.x+p.body.w/2.f, p.position.y+p.body.y+p.body.h/2.f};
}

Rect camera_view(const FollowCamera& c, int map_w, int map_h, int w, int h) {
    if (w<=0 || h<=0 || map_w<=0 || map_h<=0) throw std::runtime_error("invalid camera or map size");
    auto clamp=[](double v, int map, int view) {
        double limit=std::max(0,map/2-view/2);
        return std::clamp(v,-limit,limit);
    };
    double cx=clamp(c.x,map_w,w)+c.shake_x, cy=clamp(c.y,map_h,h)+c.shake_y;
    return {int(std::lround(cx-w/2.0)),int(std::lround(cy-h/2.0)),w,h};
}
}
