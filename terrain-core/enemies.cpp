#include "enemies.hpp"
#include "animation_ini.hpp"
#include "map_reader.hpp"

#include <algorithm>
#include <cmath>
#include <stdexcept>

namespace ag {
namespace {
Animation clip(const detail::AnimationIni& ini, const char* section) {
    Animation a{sprite_key(ini.value("name",section)),ini.integer("frames",section,1,32767),
                ini.integer("sprx",section),ini.integer("spry",section),ini.integer("time",section,10,32767)/10};
    return a;
}
float real(const detail::AnimationIni& ini, const char* key, const char* section) {
    const auto& text=ini.value(key,section);
    std::size_t used=0;
    float v=std::stof(text,&used);
    if (used!=text.size() || !std::isfinite(v)) throw std::runtime_error(std::string("invalid turtle value: ")+key);
    return v;
}

// 0x440580 / 0x440700: a wall just ahead, or no floor within 72 units below the next step.
bool blocked(const Turtle& t, const TurtleConfig& c, const std::vector<Segment>& lines) {
    Point probe{t.position.x,t.position.y-2}, step{t.facing*0.7f,0};
    move_body(probe,step,c.body,lines);
    if (std::abs(probe.x-t.position.x)<0.35f) return true;
    double x=t.position.x+t.facing*(c.body.w/2.0+2.8), top=t.position.y-4, bottom=t.position.y+72;
    for (const auto& s : lines) {
        if ((s.tag & 0x10) || s.x1==s.x2) continue;
        double lo=std::min(s.x1,s.x2), hi=std::max(s.x1,s.x2);
        if (x<lo || x>hi) continue;
        double y=s.y1+(x-s.x1)*(double(s.y2)-s.y1)/(double(s.x2)-s.x1);
        if (y>=top && y<=bottom) return false;
    }
    return true;
}

void pick_idle(Turtles& all, Turtle& t) { t.clip=1+unsigned(all.rand15()%3); t.phase=0; }
}

Turtles read_turtles(const Bytes& bytes, const Map& map, const Bytes& ini_bytes) {
    Turtles all;
    detail::visit_layer_type(bytes,map,"enemy",1107,[&](unsigned index, Block b) {
        auto p=detail::numeric_properties(bytes,b);
        if (p.count(145) && p[145]!=7) return;        // other cWarrior kinds are not in level 1
        auto anchor=detail::placed_anchor(bytes,b,index,"enemy");
        // MAP 54 is a 16-bit field holding a signed offset (65336 = -200).
        long raw=p.count(54) ? long(p[54]) : 0;
        int range=int(raw>32767 ? raw-65536 : raw);
        Turtle t{};
        t.instance=index;
        t.position=anchor;
        t.low=anchor.x+std::min(0,range);
        t.high=anchor.x+std::max(0,range);
        t.facing=range<1 ? -1 : 1;
        t.state=3;
        t.idle_time=p.count(140) ? int(p[140]) : 2000;
        t.first_idle=p.count(53) && p[53]>0 ? int(p[53]) : t.idle_time;
        t.clip=1;
        all.list.push_back(t);
    });
    if (all.list.empty()) return all;
    detail::AnimationIni ini(ini_bytes,"turtle",{"default","sleep","idle0","idle1","idle2","move","param","damage","drop_item"});
    auto& c=all.config;
    c.idle={clip(ini,"sleep"),clip(ini,"idle0"),clip(ini,"idle1"),clip(ini,"idle2")};
    c.move=clip(ini,"move");
    c.body={ini.integer("bbx","default"),ini.integer("bby","default"),ini.integer("bbxs","default",1,32767),ini.integer("bbys","default",1,32767)};
    c.accel=real(ini,"accel","param"); c.max_velocity=real(ini,"max_velocity","param");
    c.damp=real(ini,"damp","param"); c.gravity=real(ini,"gravity","param"); c.idle_damp=real(ini,"idle_damp","param");
    c.damage=real(ini,"coll_damage","damage"); c.impulse=real(ini,"impulse_vel","damage");
    c.impulse_ticks=ini.integer("impulse_time","damage",0,32767)*100/1000-1;
    c.knock_x=real(ini,"damage_vel_x","damage"); c.knock_y=real(ini,"damage_vel_y","damage");
    c.drop_min=ini.integer("min","drop_item",0,100); c.drop_delta=ini.integer("delta","drop_item",0,100);
    c.drop_angle0=ini.integer("a0","drop_item",-360,360); c.drop_angle1=ini.integer("a1","drop_item",-360,360);
    for (auto& t : all.list) t.timer=t.idle_time-t.first_idle;
    return all;
}

std::vector<std::string> turtle_sprite_keys(const Turtles& all) {
    std::vector<std::string> keys;
    if (all.list.empty()) return keys;
    for (const auto& a : all.config.idle) keys.push_back(a.sprite);
    keys.push_back(all.config.move.sprite);
    return keys;
}

void step_turtles(Turtles& all, const std::vector<Segment>& lines) {
    const auto& c=all.config;
    for (auto& t : all.list) {
        if (!t.active) continue;
        if (t.state==16) {
            // 0x44a9f0: collision masks are cleared, so the stunned turtle falls through the floor.
            t.velocity.y+=c.gravity;
            t.position.x+=t.velocity.x;
            t.position.y+=t.velocity.y;
            if (++t.stunned_ticks>300) t.active=false;
            continue;
        }
        if (t.state==3) {
            t.velocity.x*=c.idle_damp;
            t.timer+=10;
            if (t.timer>=t.idle_time) {
                t.facing=t.position.x-t.low>t.high-t.position.x ? -1 : 1;
                if (blocked(t,c,lines)) t.facing=-t.facing;
                t.state=4;
                t.timer=0;
                t.phase=0;
            }
        } else {
            t.velocity.x=std::clamp(t.velocity.x*c.damp+c.accel*t.facing,-c.max_velocity,c.max_velocity);
            bool past=t.facing>0 ? t.position.x>=t.high : t.position.x<=t.low;
            if (past || blocked(t,c,lines)) {
                t.facing=-t.facing;
                t.state=3;
                t.timer=0;
                pick_idle(all,t);
            }
        }
        t.velocity.y+=c.gravity;
        move_body(t.position,t.velocity,c.body,lines);
        const auto& a=t.state==4 ? c.move : c.idle[t.clip];
        int span=a.frames*1024;
        t.phase+=span/a.duration_ticks;
        if (t.phase>=span) {
            if (t.state==3) pick_idle(all,t);
            else t.phase%=span;
        }
    }
}

TurtleContact touch_turtles(Turtles& all, PlatformPlayer& hero) {
    TurtleContact result;
    if (hero.dying || hero.winning) return result;
    const auto& c=all.config;
    double hx=hero.position.x+hero.body.x, hy=hero.position.y+hero.body.y;
    for (auto& t : all.list) {
        if (!t.active || t.state==16) continue;
        double tx=t.position.x+c.body.x, ty=t.position.y+c.body.y;
        if (hx>=tx+c.body.w || tx>=hx+hero.body.w || hy>=ty+c.body.h || ty>=hy+hero.body.h) continue;
        double feet=hy+hero.body.h;
        if (feet<ty+0.8*c.body.h) {
            t.state=16;
            t.velocity={0,-10};
            t.stunned_ticks=0;
            bounce_player(hero,c.impulse,c.impulse_ticks);
            result.stomped=true;
            result.drops=c.drop_min+((all.rand15()*c.drop_delta)>>15);
            result.at={t.position.x,float(ty)};
            return result;
        }
        double hero_centre=hx+hero.body.w/2.0, turtle_centre=tx+c.body.w/2.0;
        float kx=hero_centre>turtle_centre ? c.knock_x : -c.knock_x;
        result.hurt=hit_player(hero,{kx,c.knock_y});
        return result;
    }
    return result;
}

void draw_turtles(Image& out, Rect view, const Turtles& all, const CollectibleSpriteLookup& lookup) {
    const auto& c=all.config;
    for (const auto& t : all.list) {
        if (!t.active) continue;
        const auto& a=t.state==4 ? c.move : c.idle[t.clip];
        const Image& strip=lookup(a.sprite);
        if (strip.h%a.frames) throw std::runtime_error("invalid turtle strip");
        bool mirror=t.facing>0;
        int ox=mirror ? 2*c.body.x+c.body.w-strip.w-a.offset_x : a.offset_x;
        int frame=std::clamp(t.phase/1024,0,a.frames-1);
        draw_player_frame(out,view,t.position,strip,a.frames,t.state==16 ? 0 : frame,ox,a.offset_y,mirror);
    }
}
}
