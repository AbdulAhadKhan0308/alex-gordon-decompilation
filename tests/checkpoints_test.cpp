#include "checkpoints.hpp"
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <stdexcept>

namespace {
using namespace ag;
void check(bool ok, const char* message) { if (!ok) throw std::runtime_error(message); }
bool same(Point a, Point b) { return a.x==b.x && a.y==b.y; }

void contacts(Checkpoints flags) {
    const Point start{-5831,-57}, a=flags.markers.at(0).anchor, b=flags.markers.at(1).anchor;
    PlatformPlayer p;
    p.body={-20,-130,40,130};
    p.grounded=false;
    p.position={a.x+flags.body.x-p.body.x-p.body.w,a.y};
    flags.step(p);
    check(flags.current==0 && same(flags.respawn_anchor(start),start),"empty contact must keep original spawn");
    p.position.x+=0.5f;
    flags.step(p);
    check(flags.current==1 && flags.markers[0].clip==1 && same(flags.respawn_anchor(start),a),
          "partial airborne overlap must save map anchor before wake completes");
    for (int i=0;i<=flags.animations[1].duration_ticks+1;++i) flags.step(p);
    check(flags.markers[0].clip>=2 && flags.markers[0].clip<=7,"sustained contact restarted wake animation");
    p.position=b;
    flags.step(p);
    p.position=a;
    flags.step(p);
    check(flags.current==2 && same(flags.respawn_anchor(start),b) && flags.markers[0].clip>=2,
          "revisiting an awake Lucky replaced the newer checkpoint");
}

Bytes read(const std::filesystem::path& path) {
    std::ifstream f(path,std::ios::binary);
    if (!f) throw std::runtime_error("cannot read "+path.string());
    return {std::istreambuf_iterator<char>(f),{}};
}

void installed(const std::filesystem::path& data) {
    auto bytes=read(data/"maps"/"map1-1.map"), ini=read(data/"objects"/"checkpoint"/"checkpoint.ini");
    auto map=read_map(bytes);
    auto flags=read_checkpoints(bytes,map,ini);
    check(flags.markers.size()==3 && same(flags.markers[0].anchor,{-1960,-560}) &&
          same(flags.markers[1].anchor,{831,-179}) && same(flags.markers[2].anchor,{3409,-82}),
          "must select the three Lucky placements, not tutorial proxies");
    contacts(flags);
    PlatformPlayer p;
    p.body={-20,-130,40,130};
    for (unsigned i : {2u,0u,1u,2u}) {
        p.position=flags.markers[i].anchor;
        flags.step(p);
    }
    check(flags.current==2 && same(flags.respawn_anchor({}),{831,-179}),"out-of-order contact or one-shot guard failed");
    for (auto& block:map.instances) {
        if (map.definitions.at(block.tag).tag!=1104) continue;
        block.end=block.payload+31;
        try { read_checkpoints(bytes,map,ini); } catch (const std::runtime_error&) { return; }
        throw std::runtime_error("truncated Lucky placement was accepted");
    }
    throw std::runtime_error("missing Lucky placement");
}
}

int main(int argc,char** argv) {
    try {
        Checkpoints flags;
        flags.body={-80,-150,160,300};
        flags.markers={{{60,90}},{{450,100}}};
        for (auto& a:flags.animations) a={"test",2,0,0,4};
        contacts(flags);
        if (argc==2) installed(argv[1]);
        else if (argc!=1) throw std::runtime_error("usage: checkpoints_test [GAME_DATA_DIRECTORY]");
        std::cout<<"Checkpoint contact, wake, replacement and revisit checks passed\n";
    } catch (const std::exception& e) { std::cerr<<e.what()<<'\n'; return 1; }
}
