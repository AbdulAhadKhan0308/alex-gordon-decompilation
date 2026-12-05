#include "player.hpp"

#include <algorithm>
#include <cmath>
#include <optional>
#include <stdexcept>

namespace ag {
namespace {
struct Hit { double time, nx, ny; };

// Sweep a box against a finite segment. Axis-aligned faces and the line normal
// suffice; using the infinite line alone would snag Alex beyond platform ends.
std::optional<Hit> sweep(const PlatformPlayer& p, Point delta, const Segment& s) {
    if (s.tag & 0x10) return {};
    const double dx=s.x2-s.x1, dy=s.y2-s.y1, len=std::hypot(dx,dy);
    if (!len) return {};
    const double hw=p.body.w*.5, hh=p.body.h*.5;
    const double cx=p.position.x+p.body.x+hw, cy=p.position.y+p.body.y+hh;
    const double nx=dy/len, ny=-dx/len;
    if (!(s.tag&1)) {
        // One-way floors do not obstruct an upward jump or an approach from underneath.
        if (ny>=0 || delta.y<0 || (cx-s.x1)*nx+(cy-s.y1)*ny < hw*std::abs(nx)+hh*std::abs(ny)-0.002)
            return {};
    }
    Hit hit{-1.e30,0,0};
    double leave=1;
    auto axis=[&](double ax,double ay) {
        double a=s.x1*ax+s.y1*ay,b=s.x2*ax+s.y2*ay, r=hw*std::abs(ax)+hh*std::abs(ay);
        double c=cx*ax+cy*ay, v=delta.x*ax+delta.y*ay;
        double lo=std::min(a,b)-r-c, hi=std::max(a,b)+r-c;
        if (std::abs(v)<1.e-9) return lo < 0 && hi > 0;
        double t0=lo/v, t1=hi/v;
        if (t0>t1) std::swap(t0,t1);
        if (t0>hit.time) hit={t0,v>0?-ax:ax,v>0?-ay:ay};
        leave=std::min(leave,t1);
        return hit.time<=leave;
    };
    if (!axis(nx,ny) || !axis(1,0) || !axis(0,1) || hit.time > 1 || hit.time < -0.002 ||
        leave<=0 || (!(s.tag&1) && hit.ny>=0)) return {};
    hit.time=std::max(0.,hit.time);
    return hit;
}
}

void step_player(PlatformPlayer& p, const std::vector<Segment>& lines, int dir, bool jump) {
    if (dir < -1 || dir > 1) throw std::invalid_argument("invalid horizontal direction");
    auto& v=p.velocity;
    v.x*=0.9f;
    v.y*=0.9f;
    if (dir!=p.direction) v.x=0;
    p.direction=dir;
    if (dir) p.face_left=dir<0;
    if (std::abs(v.x)<3) v.x=std::clamp(v.x+dir,-3.f,3.f);
    v.y+=0.6f;
    if (jump && p.grounded) {
        v.y-=3;
        p.jump_ticks=50;
    } else if (p.jump_ticks) {
        v.y+=(p.jump_ticks-- * -1.7f)*(1.f/50);
    }

    p.grounded=false;
    for (int pass=0; pass<4; ++pass) {
        Point delta=v;
        if (delta.x==0 && delta.y==0) break;
        std::optional<Hit> first;
        for (const auto& line : lines) {
            auto hit=sweep(p,delta,line);
            if (hit && (!first || hit->time<first->time)) first=hit;
        }
        double t=first ? first->time : 1;
        p.position.x+=float(delta.x*t);
        p.position.y+=float(delta.y*t);
        if (!first) break;
        double normal_speed=v.x*first->nx+v.y*first->ny;
        v.x-=float(first->nx*normal_speed);
        v.y-=float(first->ny*normal_speed);
        if (first->ny < -0.2) { p.grounded=true; p.jump_ticks=0; }
        // Windows stores the contact position and the full tangential velocity,
        // then integrates that velocity; it does not multiply the tangent by 1-t.
    }
    auto next=p.grounded ? (dir ? Action::run : Action::stand) : (v.y<0 ? Action::rise : Action::fall);
    if (next!=p.action) { p.action=next; p.phase=0; }
    else {
        auto& a=p.clip();
        int length=a.frames*1024;
        p.phase+=length/a.duration_ticks;
        if (next==Action::rise || next==Action::fall) p.phase=std::min(p.phase,length-1);
        else p.phase%=length;
    }
}
}
