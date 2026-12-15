#include "traps.hpp"
#include "map_reader.hpp"

#include <algorithm>
#include <cmath>
#include <stdexcept>

namespace ag {
namespace {
constexpr int spent=-1000000;

Rect bounds_of(const Tile& t) {
    return {int(t.ox),int(t.oy),int(t.width),int(t.height)};
}

bool touches(const PlatformPlayer& hero,Rect r) {
    float left=hero.position.x+hero.body.x,top=hero.position.y+hero.body.y;
    return left<r.x+r.w && r.x<left+hero.body.w && top<r.y+r.h && r.y<top+hero.body.h;
}

void draw_object(Image& out,Rect view,Tile t,const LoadSprite& load) {
    float reach=t.width+t.height;
    if (t.x+reach<view.x || t.x-reach>view.x+view.w || t.y+reach<view.y || t.y-reach>view.y+view.h) return;
    draw_shaped(out,view,t,load(t.sprite),{},0);
}
}

Traps read_traps(const Bytes& bytes,const Map& map) {
    Traps result;
    for (unsigned i=0;i<map.instances.size();++i) {
        auto b=map.instances[i];
        auto type=map.definitions[b.tag].tag;
        if (type!=1111 && type!=1113) continue;
        auto p=detail::numeric_properties(bytes,b);
        int kind=int(p.at(145));
        if (kind<0 || kind>Trap::cactus || (type==1111)!=(kind==Trap::rock))
            throw std::runtime_error("unknown moving hazard");
        auto& t=result.sources.emplace_back();
        t.kind=Trap::Kind(kind);
        t.tile=detail::read_quad(bytes,map,i);
        if (t.tile.width<1 || t.tile.height<1) throw std::runtime_error("invalid hazard size");
        if (type==1111) {
            t.velocity.x=detail::signed_offset(p.at(112))/10;
            t.gravity=.5f;
            t.range_x=350;
            t.range_y=400;
        } else {
            t.velocity={detail::signed_offset(p.at(124))/100,detail::signed_offset(p.at(125))/100};
            t.gravity=float(p.at(113)/100);
            t.range_x=int(p.at(128));
            t.range_y=int(p.at(129));
            t.warning=int(p.at(123))/10;
            t.recharge=int(p.at(121))/10;
            t.shots=int(p.at(131));
            t.interval=int(p.at(122))/10;
            t.pause=int(p.at(132))/10;
            if (t.gravity<0 || t.warning<0 || t.recharge<0 || t.shots<0 || t.shots>16 ||
                (t.emitter() && (t.interval<1 || t.pause<1)))
                throw std::runtime_error("invalid hazard timing");
            if (t.kind==Trap::thorn) t.tile.flip_x=t.velocity.x>0;
        }
    }
    result.timers.resize(result.sources.size());
    return result;
}

bool Traps::step(PlatformPlayer& hero,Enemies& enemies,const std::vector<Segment>& lines) {
    bool damage=false;
    for (unsigned i=0;i<sources.size();++i) {
        const auto& t=sources[i];
        int& timer=timers[i];
        if (timer==spent) continue;
        if (timer<0) { ++timer; continue; }
        float dx=std::abs(hero.position.x-t.tile.x), dy=hero.position.y-t.tile.y;
        if (t.emitter()) {
            if (!timer) {
                if (dx>580 || std::abs(dy)>450) continue;
                timer=t.shots*t.interval;
            }
            if (--timer%t.interval==0)
                moving.push_back({i,{t.tile.x,t.tile.y},t.velocity});
            if (!timer) timer=-t.pause;
            continue;
        }

        if (t.kind==Trap::cone || t.kind==Trap::spike || t.kind==Trap::icicle) {
            auto box=bounds_of(t.tile);
            box.x+=int(t.tile.x); box.y+=int(t.tile.y);
            if (touches(hero,box) && hit_player(hero,{0,4})) damage=true;
        }
        if (!timer) {
            if (dx>t.range_x || dy>t.range_y || (t.kind==Trap::rock ? dy< -t.range_y : dy<0)) continue;
            timer=t.warning;
        }
        if (timer && --timer) continue;
        moving.push_back({i,{t.tile.x,t.tile.y},t.velocity});
        timer=t.recharge ? -t.recharge : spent;
    }
    moving.erase(std::remove_if(moving.begin(),moving.end(),[&](MovingHazard& h) {
        const auto& t=sources[h.source];
        Rect body=bounds_of(t.tile);
        if (++h.age>500) return true;
        if (!h.resting) {
            float before=h.at.x;
            h.velocity.y=std::min(h.velocity.y+t.gravity,14.f);
            bool floor=move_body(h.at,h.velocity,body,lines);
            if (t.kind==Trap::rock || h.kicked) {
                h.angle-=360.f*(h.at.x-before)/(3.14159265f*t.tile.width);
                if (std::abs(h.at.x-before)<.001f && floor) return true;
            } else if (floor) {
                if (t.kind!=Trap::cone) return true;
                h.resting=true;
                h.age=0;
            } else if (t.kind==Trap::thorn && h.velocity.x==0) return true;
        }
        body.x+=int(h.at.x);
        body.y+=int(h.at.y);
        if (!h.resting && knock_down_enemies(enemies,body) && t.kind!=Trap::rock) return true;
        if (!h.kicked && touches(hero,body)) {
            if (h.resting) {
                h.resting=false;
                h.kicked=true;
                h.velocity={hero.face_left ? -6.f : 6.f,-3};
                h.age=0;
            } else {
                if (hit_player(hero,{hero.position.x<h.at.x ? -4.f : 4.f,-4})) damage=true;
                if (t.kind!=Trap::rock) return true;
            }
        }
        return false;
    }),moving.end());
    return damage;
}

void Traps::draw(Image& out,Rect view,const LoadSprite& load) const {
    for (unsigned i=0;i<sources.size();++i) {
        const auto& t=sources[i];
        if (t.emitter() || timers[i]<0) continue;
        auto tile=t.tile;
        if (timers[i]>0) tile.x+=timers[i]%6<3 ? 2 : -2;
        draw_object(out,view,tile,load);
    }
    for (const auto& h:moving) {
        auto tile=sources[h.source].tile;
        tile.x=h.at.x; tile.y=h.at.y; tile.angle+=h.angle;
        draw_object(out,view,tile,load);
    }
}
}
