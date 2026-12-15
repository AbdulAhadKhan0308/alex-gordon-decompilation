#include "player.hpp"
#include "animation_ini.hpp"

#include <algorithm>
#include <cmath>
#include <limits>
#include <stdexcept>

namespace ag {
namespace {
detail::AnimationIni hero_config(const Bytes& ini) {
    return {ini,"hero",{"stand","default","run","jump_up","jump_down","damage","die","win",
                        "swim","swim_boost","swim_idle_in","swim_idle","v_rope","h_rope","d_rope","stair","tunnel","jump_double","walk"}};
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
    if (floor.y1!=floor.y2)
        throw std::runtime_error("unsupported player start surface (expected a flat WRF line)");
    return {spawn,{spawn.x,float(nearest-by-bh)},support,sprite_key(config.value("name")),frames,
            config.integer("sprx"),config.integer("spry")};
}

PlatformPlayer platform_player(const StandingPlayer& start, const Bytes& ini) {
    auto cfg=hero_config(ini);
    PlatformPlayer p;
    p.position=start.rest;
    auto body=[&](const char* section) {
        return Rect{cfg.integer("bbx",section),cfg.integer("bby",section),
                    cfg.integer("bbxs",section,1),cfg.integer("bbys",section,1)};
    };
    p.body=p.standing_body=body("stand");
    p.swim_body=body("swim");
    int i=0;
    for (auto section : {"stand","run","jump_up","jump_down","damage","die","win",
                         "swim","swim_boost","swim_idle_in","swim_idle","v_rope","h_rope","d_rope","stair","tunnel","jump_double","walk"}) {
        auto& a=p.animations[i++];
        a={sprite_key(cfg.value("name",section)),cfg.integer("frames",section),cfg.integer("sprx",section),
           cfg.integer("spry",section),cfg.integer("time",section)/10};
        if (a.frames<=0 || a.duration_ticks<=0 || p.body.w<=0 || p.body.h<=0)
            throw std::runtime_error("invalid playable hero animation or body");
    }
    return p;
}

void respawn_player(PlatformPlayer& p, Point anchor) {
    if (p.swimming) p.body=p.standing_body;
    p.swimming=false;
    p.air=PlatformPlayer::full_air;
    p.idle_ticks=0;
    p.grip=p.rotator=-1;
    p.release_ticks=0;
    p.swing=p.swing_speed=0;
    p.position=anchor;
    p.velocity={};
    p.direction=p.jump_ticks=p.phase=0;
    p.air_jump=p.rolling=false;
    p.ice_boots=p.sneaking=false;
    p.boost_ticks=p.boost_total=0;
    p.boost_power=p.boost_x=0;
    p.invulnerable=p.blink=p.hurt_ticks=0;
    p.dying=p.winning=p.cheering=p.finished=false;
    p.face_left=false;
    // Restore the saved world anchor, then let WRF contact resolve support on the next tick.
    p.grounded=false;
    p.action=Action::stand;
}

bool hit_player(PlatformPlayer& p, Point knockback) {
    if (p.invulnerable>0 || p.dying || p.winning || p.rotator>=0) return false;
    p.grip=-1;
    p.velocity.x+=knockback.x;
    p.velocity.y+=knockback.y;
    p.invulnerable=100;
    p.blink=5;
    p.hurt_ticks=p.animations[unsigned(Action::hurt)].duration_ticks;
    return true;
}

void bounce_player(PlatformPlayer& p, float impulse, int ticks) {
    p.grip=-1;
    p.velocity.y-=impulse;
    p.boost_ticks=p.boost_total=std::max(ticks,0);
    p.boost_power=impulse;
    p.boost_x=0;
    p.jump_ticks=0;
    p.air_jump=true;
    p.rolling=false;
    p.grounded=false;
}
}
