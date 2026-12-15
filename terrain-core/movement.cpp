#include "player.hpp"

#include <algorithm>
#include <cmath>
#include <optional>
#include <stdexcept>

namespace ag {
namespace {
struct Hit { double time, nx, ny; };
// px/tick. A slower approach is not a hit: after a slide the velocity is parallel to the line up to float
// rounding, and dividing the gap by that rounding gave endless zero-time hits that froze Alex on slopes.
// Anything that slips in this way is pushed back out on the next tick.
constexpr double min_approach=1e-4;
// px. An overlap this shallow is float rounding at a contact (x near 6400 rounds to 0.0005) and counts
// as touching; deeper overlaps are pushed out. Both checks share it so neither can wave a line through.
constexpr double skin=0.002;

// Sweep a box against a finite segment. Axis-aligned faces and the line normal
// suffice; using the infinite line alone would snag Alex beyond platform ends.
std::optional<Hit> sweep(Point position, Rect body, Point delta, const Segment& s) {
    if (s.tag & 0x10) return {};
    const double x=double(position.x)+body.x,y=double(position.y)+body.y;
    if (x+std::max(0.f,delta.x)+body.w<std::min(s.x1,s.x2) || x+std::min(0.f,delta.x)>std::max(s.x1,s.x2) ||
        y+std::max(0.f,delta.y)+body.h<std::min(s.y1,s.y2) || y+std::min(0.f,delta.y)>std::max(s.y1,s.y2)) return {};
    const double dx=s.x2-s.x1, dy=s.y2-s.y1, len=std::hypot(dx,dy);
    if (!len) return {};
    const double hw=body.w*.5, hh=body.h*.5;
    const double cx=position.x+body.x+hw, cy=position.y+body.y+hh;
    const double nx=dy/len, ny=-dx/len;
    const bool solid=s.tag&1;
    if (!solid) {
        // One-way floors do not obstruct an upward jump or an approach from underneath.
        if (ny>=0 || delta.y<0 || (cx-s.x1)*nx+(cy-s.y1)*ny < hw*std::abs(nx)+hh*std::abs(ny)-0.002)
            return {};
    }
    Hit hit{-1.e30,0,0};
    double leave=1, approach=0;
    auto axis=[&](double ax,double ay) {
        double a=s.x1*ax+s.y1*ay,b=s.x2*ax+s.y2*ay, r=hw*std::abs(ax)+hh*std::abs(ay);
        double c=cx*ax+cy*ay, v=delta.x*ax+delta.y*ay;
        double lo=std::min(a,b)-r-c, hi=std::max(a,b)+r-c;
        if (std::abs(v)<1.e-9) return lo < 0 && hi > 0;
        double t0=lo/v, t1=hi/v;
        if (t0>t1) std::swap(t0,t1);
        if (t0>hit.time) { hit={t0,v>0?-ax:ax,v>0?-ay:ay}; approach=std::abs(v); }
        leave=std::min(leave,t1);
        return hit.time<=leave;
    };
    if (!axis(nx,ny) || !axis(1,0) || !axis(0,1) || hit.time > 1 || leave<=0 || approach<min_approach) return {};
    // A solid line the box overlaps more deeply than the skin is pushed out in move_body, as the original
    // does; the old time-based tolerance let float rounding on slopes (0.0009 px at 0.44 px/tick) drop Alex
    // straight through.
    if (solid ? hit.time<0 && -hit.time*approach>skin : (hit.time < -0.002 || hit.ny>=0)) return {};
    hit.time=std::max(0.,hit.time);
    return hit;
}

// Game.exe 0x4389c0 reports a solid line the box already overlaps with t = -depth along the line's
// outward normal (dy,-dx)/len, at any depth and whichever way the hero moves; the response at 0x4399f0
// then moves the hero out by that depth. One-way lines keep their own rule above.
bool push_out(Point& position, Point& v, Rect body, const Segment& s) {
    if (!(s.tag&1) || (s.tag&0x10)) return false;
    const double hw=body.w*.5, hh=body.h*.5;
    const double cx=position.x+body.x+hw, cy=position.y+body.y+hh;
    if (cx+hw<=std::min(s.x1,s.x2) || cx-hw>=std::max(s.x1,s.x2) ||
        cy+hh<=std::min(s.y1,s.y2) || cy-hh>=std::max(s.y1,s.y2)) return false;
    const double dx=s.x2-s.x1, dy=s.y2-s.y1, len=std::hypot(dx,dy);
    if (!len) return false;
    const double nx=dy/len, ny=-dx/len, reach=hw*std::abs(nx)+hh*std::abs(ny);
    const double depth=reach-((cx-s.x1)*nx+(cy-s.y1)*ny);
    if (depth<=skin || depth>=2*reach) return false;
    position.x=float(position.x+nx*depth);
    position.y=float(position.y+ny*depth);
    // 0x4399f0 changes the velocity only when it points into the line (0x4394a0, zero bounce and friction).
    const double into=v.x*nx+v.y*ny;
    if (into<0) {
        v.x-=float(nx*into);
        v.y-=float(ny*into);
    }
    // Standing contact, not a jump leaving a floor it still grazes.
    return ny<-0.2 && into<=min_approach;
}
}

bool move_body(Point& position, Point& v, Rect body, const std::vector<Segment>& lines, bool descend) {
    bool grounded=false;
    for (const auto& line : lines) grounded|=push_out(position,v,body,line);
    for (int pass=0; pass<4; ++pass) {
        Point delta=v;
        if (delta.x==0 && delta.y==0) break;
        std::optional<Hit> first;
        for (const auto& line : lines) {
            if (descend && !(line.tag&9)) continue;
            auto hit=sweep(position,body,delta,line);
            if (hit && (!first || hit->time<first->time)) first=hit;
        }
        double t=first ? first->time : 1;
        position.x+=float(delta.x*t);
        position.y+=float(delta.y*t);
        if (!first) break;
        double normal_speed=v.x*first->nx+v.y*first->ny;
        v.x-=float(first->nx*normal_speed);
        v.y-=float(first->ny*normal_speed);
        if (first->ny < -0.2) grounded=true;
        // Windows stores the contact position and the full tangential velocity,
        // then integrates that velocity; it does not multiply the tangent by 1-t.
    }
    return grounded;
}

namespace {
bool on_ice(const PlatformPlayer& p, const std::vector<Segment>& lines) {
    if (!p.grounded || p.ice_boots) return false;
    float x=p.position.x+p.body.x, feet=p.position.y+p.body.y+p.body.h;
    for (const auto& s:lines)
        if ((s.tag&4) && s.y1==s.y2 && std::abs(s.y1-feet)<0.01f && x<s.x2 && x+p.body.w>s.x1)
            return true;
    return false;
}

void step_dry(PlatformPlayer& p, const std::vector<Segment>& lines, int dir, bool jump, bool descend=false) {
    auto& v=p.velocity;
    bool slip=on_ice(p,lines);
    bool launched=p.boost_ticks>0 && p.boost_x!=0;
    v.x*=slip ? 0.985f : 0.9f;
    v.y*=0.9f;
    if (dir!=p.direction && !slip && !launched) v.x=0;
    p.direction=dir;
    if (dir) p.face_left=dir<0;
    if (p.sneaking && !slip) v.x=float(dir);
    else if (!launched && std::abs(v.x)<3) v.x=std::clamp(v.x+dir*(slip ? .2f : 1.f),-3.f,3.f);
    v.y+=0.6f;
    if (jump && (p.grounded || p.air_jump)) {
        p.rolling=!p.grounded;
        p.air_jump=p.grounded;
        p.boost_ticks=0;
        v.y=p.rolling ? -2.4f : v.y-3;
        p.jump_ticks=50;
    } else if (p.jump_ticks) {
        v.y+=(p.jump_ticks-- * -1.7f)*(1.f/50);
    } else if (p.boost_ticks) {
        // Port inference: the rebound thrust fades linearly, like the normal jump's.
        float remaining=float(p.boost_ticks--);
        v.x+=p.boost_x*remaining/float(p.boost_total);
        v.y-=p.boost_power*remaining/float(p.boost_total);
    }

    p.grounded=move_body(p.position,v,p.body,lines,descend);
    if (p.grounded) {
        p.jump_ticks=p.boost_ticks=0;
        p.air_jump=p.rolling=false;
    }
}

// Do not let changing from the low swim pose to the standing body lift the player through a ceiling.
bool can_stand(const PlatformPlayer& p, const std::vector<Segment>& lines) {
    Point test=p.position, v{};
    for (const auto& s:lines) {
        push_out(test,v,p.standing_body,s);
        if (test.x!=p.position.x || test.y!=p.position.y) return false;
    }
    return true;
}

bool near_spring(const PlatformPlayer& p, const Water& water) {
    const float x=p.position.x+p.body.x, y=p.position.y+p.body.y;
    for (auto r:water.springs)
        if (x<r.x+r.w && x+p.body.w>r.x && y<r.y+r.h && y+p.body.h>r.y) return true;
    return false;
}

void swim(PlatformPlayer& p, const std::vector<Segment>& lines, Controls input, const Water& water) {
    if (input.jump && water.surface && p.position.y+p.body.y<=*water.surface+32 && can_stand(p,lines)) {
        p.swimming=false;
        p.body=p.standing_body;
        p.air=PlatformPlayer::full_air;
        p.grounded=true;
        p.velocity.y=-3;
        step_dry(p,lines,input.x,true);
        return;
    }
    auto& v=p.velocity;
    bool moving=input.x || input.y;
    float speed=input.boost ? 4.5f : 2.25f;
    if (input.x && input.y) speed*=0.70710678f;
    v.x+=(input.x*speed-v.x)*0.15f;
    v.y+=(input.y*speed-v.y)*0.15f;
    p.direction=input.x;
    if (input.x) p.face_left=input.x<0;
    if (water.surface) {
        float top=*water.surface-(p.body.y+p.body.h/2.f);
        if (p.position.y+v.y<top) v.y=std::max(0.f,top-p.position.y);
    }
    move_body(p.position,v,p.body,lines,input.y>0);
    if (moving) p.idle_ticks=0;
    else if (p.idle_ticks<PlatformPlayer::full_air) ++p.idle_ticks;

    // In the supplied dive the 380 px gauge loses about 9.5 px/s, roughly triple while boosting.
    if ((water.surface && p.position.y+p.body.y<=*water.surface) || near_spring(p,water))
        p.air=PlatformPlayer::full_air;
    else if (!p.winning && !p.dying) {
        p.air=std::max(0,p.air-(moving && input.boost ? 3 : 1));
        if (!p.air) p.dying=true;
    }
}

void grab(PlatformPlayer& p, const std::vector<Climb>& climbs, Controls input) {
    if (p.release_ticks || p.dying || p.winning || p.hurt_ticks || p.swimming || p.boost_ticks) return;
    float hand=p.position.y+p.body.y+16;
    for (unsigned i=0;i<climbs.size();++i) {
        const auto& c=climbs[i];
        if (p.grounded && !(c.pose==Action::ladder && input.y)) continue;
        if (c.pose==Action::tunnel && (input.y>0 || p.velocity.y>=0)) continue;
        if (c.vertical()) {
            if (std::abs(p.position.x-c.start.x)>p.body.w/2.f ||
                hand<c.start.y-8 || hand>c.end.y+8) continue;
        } else {
            if (input.y>0 || p.position.x<c.start.x-8 || p.position.x>c.end.x+8 ||
                std::abs(hand-c.height(p.position.x))>10) continue;
        }
        p.grip=int(i);
        p.air_jump=p.rolling=false;
        p.swing=p.swing_speed=0;
        p.grounded=false;
        p.jump_ticks=p.boost_ticks=0;
        p.velocity={};
        break;
    }
}

bool climb(PlatformPlayer& p, const std::vector<Segment>& lines, const Climb& c, Controls input) {
    float hand=p.position.y+p.body.y+16;
    if (input.jump || p.dying || p.winning ||
        (input.y>0 && (!c.vertical() || c.pose==Action::tunnel || hand>=c.end.y))) {
        p.grip=-1;
        p.release_ticks=15;
        p.velocity={};
        p.grounded=input.jump;
        return false;
    }
    if (input.x) p.face_left=input.x<0;
    if (c.vertical()) {
        if (c.pose==Action::vertical) {
            float reach=std::clamp((hand-c.start.y)*0.25f,0.f,56.f);
            p.swing_speed=(p.swing_speed+(input.x*reach-p.swing)*0.01f)*0.94f;
            p.swing=std::clamp(p.swing+p.swing_speed,-reach,reach);
        }
        float step=c.pose==Action::tunnel ? 0 : input.y*2.5f;
        p.velocity={c.start.x+p.swing-p.position.x,std::clamp(hand+step,c.start.y,c.end.y)-hand};
    } else {
        float speed=c.pose==Action::slide ? (c.end.y>c.start.y ? 4.f : -4.f) : input.x*2.5f;
        float x=std::clamp(p.position.x+speed,c.start.x,c.end.x);
        p.velocity={x-p.position.x,c.height(x)-hand};
    }
    move_body(p.position,p.velocity,p.body,lines,input.y>0);
    return true;
}
}

void step_player(PlatformPlayer& p, const std::vector<Segment>& lines, Controls input, const Water& water,
                 const std::vector<Climb>& climbs) {
    if (input.x < -1 || input.x > 1 || input.y < -1 || input.y > 1)
        throw std::invalid_argument("invalid movement direction");
    if (p.dying || p.winning) input={};
    if (p.release_ticks>0) --p.release_ticks;
    if (p.rotator>=0) {
        p.velocity={};
        input={};
    } else if (p.swimming) swim(p,lines,input,water);
    else if (p.grip<0 || !climb(p,lines,climbs.at(p.grip),input)) {
        step_dry(p,lines,input.x,input.jump,input.y>0 && !input.jump);
        float centre=p.position.y+p.body.y+p.body.h/2.f;
        if (!p.dying && !p.winning && (water.submerged ||
            (water.surface && centre>=*water.surface && p.velocity.y>=0))) {
            p.swimming=true;
            p.air_jump=p.rolling=false;
            p.body=p.swim_body;
            p.grounded=false;
            p.jump_ticks=p.boost_ticks=p.idle_ticks=0;
        } else grab(p,climbs,input);
    }
    if (p.invulnerable>0) {
        --p.invulnerable;
        p.blink=p.blink<=-5 ? 5 : p.blink-1;
    }

    Action next;
    if (p.dying) next=Action::die;
    else if (p.cheering) next=Action::win;
    else if (p.rotator>=0) next=Action::stand;
    else if (p.hurt_ticks>0) { next=Action::hurt; --p.hurt_ticks; }
    else if (p.grip>=0) next=climbs[p.grip].pose;
    else if (p.swimming) {
        if (input.x || input.y) next=input.boost ? Action::swim_boost : Action::swim;
        else if (p.idle_ticks<p.animations[unsigned(Action::swim_idle_in)].duration_ticks) next=Action::swim_idle_in;
        else next=Action::swim_idle;
    } else if (p.rolling && p.velocity.y<0) next=Action::somersault;
    else next=p.grounded ? (input.x ? (p.sneaking ? Action::walk : Action::run) : Action::stand) :
                             (p.velocity.y<0 ? Action::rise : Action::fall);
    if (next!=p.action) { p.action=next; p.phase=0; p.finished=false; }
    else if (p.grip<0 || p.velocity.x!=0 || p.velocity.y!=0) {
        auto& a=p.clip();
        int length=a.frames*1024;
        p.phase+=length/a.duration_ticks;
        bool once=next==Action::die || next==Action::win;
        if (once && p.phase>=length-1) p.finished=true;
        if (once || next==Action::rise || next==Action::fall) p.phase=std::min(p.phase,length-1);
        else p.phase%=length;
    }
}
}
