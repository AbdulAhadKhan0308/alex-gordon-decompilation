#include "platforms.hpp"
#include "map_reader.hpp"

#include <algorithm>
#include <cmath>
#include <stdexcept>

namespace ag {
Platforms read_platforms(const Bytes& bytes,const Map& map,std::vector<Segment>& lines) {
    Platforms platforms;
    for (unsigned i=0;i<map.instances.size();++i) {
        auto b=map.instances[i];
        auto type=map.definitions[b.tag].tag;
        if (type!=1101 && type!=1102 && type!=1117 && type!=208) continue;
        auto props=detail::numeric_properties(bytes,b);
        auto& item=platforms.items.emplace_back();
        item.tile=detail::read_quad(bytes,map,i);
        item.origin={item.tile.x,item.tile.y};
        item.width=item.tile.width;
        if (type==1101) {
            item.kind=Platform::lift;
            item.travel={detail::signed_offset(props.at(54)),detail::signed_offset(props.at(55))};
            item.stretch=detail::signed_offset(props.at(62));
            item.offset=int(props.at(53))/10;
            item.period=int(props.at(56))/10;
            item.pause=int(props.at(61))/10;
            if (item.width+item.stretch<=0 || item.pause<0 || item.offset<0)
                throw std::runtime_error("invalid lift dimensions or timing");
        } else if (type==1102) {
            item.kind=item.tile.sprite=="objects/other/jumppad0" ? Platform::single_use : Platform::spring;
            item.impulse={detail::signed_offset(props.at(67))/100,detail::signed_offset(props.at(68))/100};
            item.thrust=-detail::signed_offset(props.at(103))/100;
            item.period=int(props.at(69))/10;
        } else {
            item.kind=type==208 ? Platform::fragile : Platform::falling;
            item.period=type==208 ? 3 : int(props.at(137))/10;
            // WRF bit 8 marks the authored collision faces. Keep these with the piece,
            // otherwise an invisible floor remains after it breaks or drops.
            auto& tile=item.tile;
            float left=tile.x+tile.ox, top=tile.y+tile.oy;
            for (auto& line:lines) {
                if (!(line.tag&8) || (line.tag&16)) continue;
                if (std::min(line.x1,line.x2)<left || std::max(line.x1,line.x2)>left+tile.width ||
                    std::min(line.y1,line.y2)<top || std::max(line.y1,line.y2)>top+tile.height) continue;
                item.surfaces.push_back(line);
                line.tag|=16;
                if (line.x1<line.x2) item.inset=line.y1-top;
            }
            if (item.surfaces.empty()) throw std::runtime_error("missing dynamic WRF surface");
        }
        if (item.period<1) throw std::runtime_error("invalid platform period");
    }
    return platforms;
}

void Platforms::advance(PlatformPlayer& p, std::vector<Segment>& lines, std::uint64_t tick) {
    for (unsigned i=0;i<items.size();++i) {
        auto& item=items[i];
        auto& t=item.tile;
        Point before{t.x,t.y};
        if (item.kind==Platform::lift) {
            int half=item.pause+item.period;
            int time=int((tick+item.offset)%(2*half));
            float u=std::clamp(float(time%half-item.pause)/item.period,0.f,1.f);
            // Interpolation between the two authored endpoints is a port approximation.
            u=(1-std::cos(u*3.14159265f))*0.5f;
            if (time>=half) u=1-u;
            t.x=item.origin.x+item.travel.x*u;
            t.y=item.origin.y+item.travel.y*u;
            t.width=item.width+item.stretch*u;
            t.ox=-t.width/2;
        } else if (item.kind==Platform::falling && item.timer) {
            int elapsed=++item.timer-item.period;
            if (elapsed>0) t.y=item.origin.y+0.12f*elapsed*elapsed;
            if (elapsed>=200) {
                t.y=item.origin.y;
                item.timer=0;
                if (rider==int(i)) rider=-1;
            }
        } else if (item.kind==Platform::spring && item.timer) --item.timer;
        if (rider==int(i) && p.grounded && !p.dying) {
            Point delta{t.x-before.x,t.y-before.y};
            move_body(p.position,delta,p.body,lines);
        }
    }
    for (const auto& item:items) {
        if (item.broken()) continue;
        if (item.kind==Platform::fragile) {
            lines.insert(lines.end(),item.surfaces.begin(),item.surfaces.end());
            continue;
        }
        const auto& t=item.tile;
        float left=t.x+t.ox;
        // Down drops through ledges, not through a trampoline or falling platform onto empty space.
        lines.push_back({left,item.top(),left+t.width,item.top(),t.width,item.kind==Platform::lift ? 2u : 8u});
    }
    rider=-1;
}

void Platforms::land(PlatformPlayer& hero,float previous_y) {
    if (hero.dying || hero.winning || hero.swimming || hero.grip>=0) return;
    float x=hero.position.x+hero.body.x, feet=hero.position.y+hero.body.y+hero.body.h;
    for (unsigned i=0;i<items.size();++i) {
        auto& item=items[i];
        if (item.broken()) continue;
        float left=item.tile.x+item.tile.ox;
        if (x>=left+item.tile.width || x+hero.body.w<=left) continue;
        if (item.kind==Platform::fragile) {
            for (const auto& s:item.surfaces) {
                if (s.y1!=s.y2) continue;
                bool landed=s.x1<s.x2 && hero.grounded && hero.position.y>previous_y && std::abs(feet-s.y1)<0.01f;
                bool bumped=s.x1>s.x2 && hero.position.y<previous_y && std::abs(hero.position.y+hero.body.y-s.y1)<0.01f;
                if (landed || bumped) { ++item.timer; break; }
            }
            continue;
        }
        if (!hero.grounded || std::abs(feet-item.top())>0.01f) continue;
        if (item.kind==Platform::spring || item.kind==Platform::single_use) {
            bounce_player(hero,-item.impulse.y,item.period);
            hero.velocity.x+=item.impulse.x;
            hero.boost_power=item.thrust;
            item.timer=item.kind==Platform::single_use ? item.period : 20;
        } else {
            rider=int(i);
            if (item.kind==Platform::falling && !item.timer) item.timer=1;
        }
        break;
    }
}

void Platforms::draw(Image& out,Rect view,const LoadSprite& load) const {
    for (const auto& item:items) {
        const auto& t=item.tile;
        if (item.broken()) continue;
        if (t.x+t.ox>view.x+view.w || t.x+t.ox+t.width<view.x ||
            item.top()>view.y+view.h || item.top()+t.height<view.y) continue;
        Shift compression{};
        if (item.kind==Platform::spring && item.timer)
            compression.y=10*std::sin(item.timer*3.14159265f/20);
        draw_shaped(out,view,t,load(t.sprite),compression,0);
        if (item.kind==Platform::fragile && item.timer)
            draw_player_frame(out,view,{t.x+t.ox,t.y+t.oy},load("objects/crack/crack"),9,item.timer*3-1,0,0,false);
    }
}
}
