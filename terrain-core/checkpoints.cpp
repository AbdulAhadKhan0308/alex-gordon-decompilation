#include "checkpoints.hpp"
#include "animation_ini.hpp"
#include "map_reader.hpp"

namespace ag {
Checkpoints read_checkpoints(const Bytes& bytes, const Map& map, const Bytes& ini) {
    Checkpoints result;
    detail::visit_layer_type(bytes,map,"checkpoints",1104,[&](unsigned index, Block b) {
        result.markers.push_back({detail::placed_anchor(bytes,b,index,"checkpoints")});
    });
    if (result.markers.empty()) return result;
    detail::AnimationIni cfg(ini,"checkpoint",{"default","sleep","wake_up","idle1","idle2","idle3","idle4","idle5","idle6"});
    result.body={cfg.integer("bbx"),cfg.integer("bby"),cfg.integer("bbxs",{},1,32767),cfg.integer("bbys",{},1,32767)};
    unsigned i=0;
    for (auto section : {"sleep","wake_up","idle1","idle2","idle3","idle4","idle5","idle6"}) {
        result.animations[i++]={sprite_key(cfg.value("name",section)),cfg.integer("frames",section,1,32767),
            cfg.integer("sprx",section),cfg.integer("spry",section),cfg.integer("time",section,10,32767)/10};
    }
    return result;
}

void Checkpoints::step(const PlatformPlayer& p) {
    const double left=double(p.position.x)+p.body.x, top=double(p.position.y)+p.body.y;
    for (unsigned i=0;i<markers.size();++i) {
        auto& m=markers[i];
        const double x=double(m.anchor.x)+body.x, y=double(m.anchor.y)+body.y;
        if (m.clip==0 && left<x+body.w && x<left+p.body.w && top<y+body.h && y<top+p.body.h) {
            current=i+1;
            m.clip=1;
            m.phase=0;
            continue;
        }
        const auto& a=animations[m.clip];
        int span=a.frames*1024;
        m.phase+=span/a.duration_ticks;
        if (m.phase>=span) {
            if (m.clip==0) m.phase%=span;
            else {
                m.clip=std::uniform_int_distribution<unsigned>(2,7)(idle_rng);
                m.phase=0;
            }
        }
    }
}

Point Checkpoints::respawn_anchor(Point start) const {
    return current ? markers.at(current-1).anchor : start;
}
}
