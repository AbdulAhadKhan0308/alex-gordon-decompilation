#include "player.hpp"
#include "animation_ini.hpp"

#include <algorithm>
#include <cmath>
#include <limits>
#include <stdexcept>

namespace ag {
namespace {
detail::AnimationIni hero_config(const Bytes& ini) {
    return {ini, "hero", {"stand","default","run","jump_up","jump_down","damage","die","win"}};
}
}

StandingPlayer standing_player(Point spawn, const std::vector<Segment>& lines, const Bytes& ini) {
    auto config=hero_config(ini);
    int bx=config.integer("bbx"), by=config.integer("bby");
    int bw=config.integer("bbxs"), bh=config.integer("bbys");
    int frames=config.integer("frames");
    if (bw<=0 || bh<=0 || frames<=0) throw std::runtime_error("invalid standing body or frame count");
    double foot=spawn.y+by+bh, left=spawn.x+bx, right=left+bw;
    double nearest=std::numeric_limits<double>::infinity();
    std::size_t support=lines.size();
    for (std::size_t i=0; i<lines.size(); ++i) {
        const auto& s=lines[i];
        if (!std::isfinite(s.x1) || !std::isfinite(s.x2) || !std::isfinite(s.y1) || !std::isfinite(s.y2))
            throw std::runtime_error("non-finite player collision segment");
        if ((s.tag & 0x10) || s.x1==s.x2) continue;
        double lo=std::max(left,double(std::min(s.x1,s.x2)));
        double hi=std::min(right,double(std::max(s.x1,s.x2)));
        if (hi<=lo) continue;
        auto height=[&](double x){ return s.y1+(x-s.x1)*(double(s.y2)-s.y1)/(double(s.x2)-s.x1); };
        auto y0=height(lo), y1=height(hi);
        if (std::max(y0,y1)<foot) continue;
        auto y=std::max(foot,std::min(y0,y1));
        if (y<nearest) { nearest=y; support=i; }
    }
    if (support==lines.size()) throw std::runtime_error("no floor below the player start");
    const auto& floor=lines[support];
    // Only the vertical, no-input contact with an ordinary flat spawn floor has been reconstructed.
    if (floor.y1!=floor.y2 || (floor.tag!=1 && floor.tag!=3))
        throw std::runtime_error("unsupported player start surface (expected a flat solid WRF line)");
    return {spawn,{spawn.x,float(nearest-by-bh)},support,sprite_key(config.value("name")),frames,
            config.integer("sprx"),config.integer("spry")};
}

PlatformPlayer platform_player(const StandingPlayer& start, const Bytes& ini) {
    auto cfg=hero_config(ini);
    PlatformPlayer p;
    p.position=start.rest;
    p.body={cfg.integer("bbx"),cfg.integer("bby"),cfg.integer("bbxs"),cfg.integer("bbys")};
    int i=0;
    for (auto section : {"stand","run","jump_up","jump_down","damage","die","win"}) {
        auto& a=p.animations[i++];
        a={sprite_key(cfg.value("name",section)),cfg.integer("frames",section),cfg.integer("sprx",section),
           cfg.integer("spry",section),cfg.integer("time",section)/10};
        if (a.frames<=0 || a.duration_ticks<=0 || p.body.w<=0 || p.body.h<=0)
            throw std::runtime_error("invalid playable hero animation or body");
    }
    return p;
}

void respawn_player(PlatformPlayer& p, Point anchor) {
    p.position=anchor;
    p.velocity={};
    p.direction=p.jump_ticks=p.phase=0;
    p.boost_ticks=p.boost_total=0;
    p.boost_power=0;
    p.invulnerable=p.blink=p.hurt_ticks=0;
    p.dying=p.winning=p.cheering=p.finished=false;
    p.face_left=false;
    // Restore the saved world anchor, then let WRF contact resolve support on the next tick.
    p.grounded=false;
    p.action=Action::stand;
}

bool hit_player(PlatformPlayer& p, Point knockback) {
    if (p.invulnerable>0 || p.dying || p.winning) return false;
    p.velocity.x+=knockback.x;
    p.velocity.y+=knockback.y;
    p.invulnerable=100;
    p.blink=5;
    p.hurt_ticks=p.animations[unsigned(Action::hurt)].duration_ticks;
    return true;
}

void bounce_player(PlatformPlayer& p, float impulse, int ticks) {
    p.velocity.y-=impulse;
    p.boost_ticks=p.boost_total=std::max(ticks,0);
    p.boost_power=impulse;
    p.jump_ticks=0;
    p.grounded=false;
}
}
