#include "player.hpp"
#include "map_reader.hpp"

#include <algorithm>
#include <cmath>
#include <map>
#include <stdexcept>

namespace ag {
namespace {
void angle_segment(Tile& t,float slope) {
    t.angle=-std::atan(slope)*57.29578f;
    t.width=std::hypot(16.f,16.f*slope)+2;
    t.ox=-t.width/2;
}
}

float Climb::sag(float grip_x) const {
    // On the 1-2 crossing the centre dips about 26 px, tapering to zero near either support.
    float reach=std::min(grip_x-start.x,end.x-grip_x);
    return std::clamp(.08f*reach,0.f,26.f);
}

std::vector<Climb> read_climbs(const Bytes& bytes, const Map& map, const std::vector<Segment>& lines) {
    // The first word of a placed tile is a one-based group reference. Adjacent ropes can be
    // only one tile apart; proximity alone cannot identify which pieces belong together.
    std::map<unsigned,Climb> groups;
    for (unsigned i=0;i<map.instances.size();++i) {
        const Block b=map.instances[i];
        if (map.definitions.at(b.tag).tag!=1109) continue;
        unsigned id=detail::Reader(bytes,b.payload,b.end).u16();
        if (!id || id>map.instances.size() || map.definitions.at(map.instances[id-1].tag).tag!=100)
            throw std::runtime_error("invalid rope or ladder group");
        auto props=detail::numeric_properties(bytes,b);
        auto pose=props.at(100) ? Action::ladder : props.at(101) ? Action::vertical : Action::horizontal;
        auto& c=groups[id];
        if (!c.pieces.empty() && c.pose!=pose) throw std::runtime_error("mixed rope orientations");
        c.pose=pose;
        auto t=detail::read_quad(bytes,map,i);
        t.x+=t.ox+t.width/2;
        t.y+=t.oy+t.height/2;
        t.ox=-t.width/2;
        t.oy=-t.height/2;
        c.pieces.push_back(std::move(t));
    }
    std::vector<Climb> result;
    for (auto& entry:groups) {
        auto& c=entry.second;
        auto ends=std::minmax_element(c.pieces.begin(),c.pieces.end(),[&](const Tile& a,const Tile& b) {
            return c.vertical() ? a.y<b.y : a.x<b.x;
        });
        c.start={ends.first->x,ends.first->y};
        c.end={ends.second->x,ends.second->y};
        if (c.vertical() ? c.start.y==c.end.y : c.start.x==c.end.x)
            throw std::runtime_error("empty climbable span");
        if (!c.vertical() && c.start.y!=c.end.y) c.pose=Action::slide;
        if (c.pose!=Action::ladder) {
            float slope=c.vertical() ? 0 : (c.end.y-c.start.y)/(c.end.x-c.start.x);
            for (auto& t:c.pieces) {
                angle_segment(t,slope);
                if (c.vertical()) t.angle=-90.f;
                else t.y=c.height(t.x);
                t.height=9;
                t.oy=-t.height/2;
            }
        }
        result.push_back(std::move(c));
    }
    // The wells have no rope tiles. Their facing vertical walls form a 64-unit shaft.
    for (const auto& a:lines) {
        if (!(a.tag&1) || a.x1!=a.x2 || a.y2<=a.y1) continue;
        for (const auto& b:lines) {
            if (!(b.tag&1) || b.x1!=b.x2 || b.y2>=b.y1 || b.x1-a.x1!=64) continue;
            float top=std::max(a.y1,b.y2), bottom=std::min(a.y2,b.y1);
            if (bottom-top>80) result.push_back({Action::tunnel,{a.x1+32,top},{a.x1+32,bottom},{}});
        }
    }
    return result;
}

void draw_climbs(Image& out, Rect view, const std::vector<Climb>& climbs, const PlatformPlayer& p,
                 const LoadSprite& load) {
    for (unsigned i=0;i<climbs.size();++i) {
        const auto& c=climbs[i];
        float dip=int(i)==p.grip && !c.vertical() ? c.sag(p.position.x) : 0;
        if (dip>0) {
            float slope=(c.end.y-c.start.y)/(c.end.x-c.start.x);
            for (auto tile:c.pieces) {
                const auto& end=tile.x<p.position.x ? c.start : c.end;
                float bend=dip/(p.position.x-end.x);
                tile.y+=bend*(tile.x-end.x);
                angle_segment(tile,slope+bend);
                draw_shaped(out,view,tile,load(tile.sprite),{},0);
            }
        } else if (int(i)!=p.grip || c.pose!=Action::vertical || p.swing==0) {
            draw_tiles(out,view,c.pieces,load);
        } else {
            float hand=p.position.y+p.body.y+16;
            for (auto tile:c.pieces) {
                float u=std::clamp((tile.y-c.start.y)/std::max(1.f,hand-c.start.y),0.f,1.f);
                tile.x+=u*p.swing;
                draw_shaped(out,view,tile,load(tile.sprite),{},0);
            }
        }
    }
}
}
