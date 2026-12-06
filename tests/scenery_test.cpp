#include "scenery.hpp"
#include "camera.hpp"

#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <stdexcept>

namespace {
using namespace ag;
void check(bool ok, const char* message) { if (!ok) throw std::runtime_error(message); }
template<class F> void rejects(F run, const char* message) {
    try { run(); } catch (const std::runtime_error&) { return; }
    throw std::runtime_error(message);
}
bool same(Rect a, Rect b) { return a.x==b.x && a.y==b.y && a.w==b.w && a.h==b.h; }

Tile quad(float x, float y, float w, float h, float angle=0) {
    Tile t{};
    t.sprite="test/quad"; t.x=x; t.y=y; t.width=w; t.height=h; t.angle=angle;
    t.diffuse.fill({255,255,255,255});
    return t;
}

void synthetic() {
    Rect camera{100,200,800,600};
    check(same(layer_view(1,1,camera),camera), "factor 1 must follow the world camera");
    check(same(layer_view(0,0,camera),{-400,-300,800,600}), "factor 0 must stay screen-fixed around the origin");
    check(same(layer_view(0.2f,0.2f,camera),{-300,-200,800,600}), "parallax must scale the camera center");

    // A 2x1 strip rotated +90 degrees about its anchor turns counter-clockwise on a y-down screen.
    Image strip(2,1);
    strip.pixels[0]={200,0,0,255};
    strip.pixels[1]={0,0,200,255};
    auto out=render({quad(0,0,2,1,90)},{-2,-2,4,4},[&](const std::string&) { return strip; });
    check(out.pixels[1*4+2].r==200 && out.pixels[0*4+2].b==200, "rotated texel order, pivot or direction");
    check(out.pixels[2*4+2].a==0 && out.pixels[2*4+3].a==0 && out.pixels[2*4+1].a==0, "unrotated or clockwise position drawn");

    std::vector<SceneryLayer> layers(5);
    layers[0]={"sky",0.2f,0.2f,false,{quad(0,0,1,1)}};
    layers[1]={"empty",0.5f,0.5f,false,{}};
    layers[2]={"back",0.2f,0.2f,false,{quad(1,0,1,1)}};
    layers[3]={"player",1,1,false,{}};
    layers[4]={"front",1.4f,1.4f,false,{quad(0,0,1,1)}};
    auto scenery=split_scenery(layers,"player");
    check(scenery.back.size()==1 && scenery.back[0].quads.size()==2 && scenery.front.size()==1,
          "same-factor layers must merge, and the actor layer must split back from front");
    rejects([&]{ split_scenery(layers,"hero"); }, "missing actor layer accepted");

    Image base(2,1), top(4,3);
    base.pixels[0]={0,0,255,255};
    top.pixels[1*4+1]={255,0,0,128};
    composite(base,top,1,1);
    check(base.pixels[0].r==128 && base.pixels[0].b==127 && base.pixels[1].a==0, "composite offset or blend");
    rejects([&]{ composite(base,top,3,0); }, "composite outside source accepted");

    int loads=0;
    Image solid(1,1);
    solid.pixels[0]={10,20,30,255};
    auto counted=[&](const std::string&) { ++loads; return solid; };
    std::vector<SceneryGroup> groups{{1,1,{quad(-10,-10,400,40)},{},{}}};
    Image frame(4,4);
    draw_scenery(frame,{0,0,4,4},groups,counted);
    draw_scenery(frame,{30,0,4,4},groups,counted);
    check(loads==1 && frame.pixels[0].g==20, "moving inside the cached margin must not re-render");
    draw_scenery(frame,{100,0,4,4},groups,counted);
    check(loads==2, "leaving the cached margin must re-render the group");

    FollowCamera cam;
    cam.snap({0,0});
    cam.follow({30,80});
    check(cam.x==0 && cam.y==0, "camera must hold inside the 30 x 80 dead zone");
    cam.follow({80,0});
    check(std::abs(cam.x-12.5)<1e-9, "horizontal catch-up is (gap-30)^3/100^2");
    cam.follow({12.5,-200});
    check(cam.y==-120, "a vertical gap beyond 160 jumps to 80");
    cam.follow({-1000,-120});
    check(cam.x==-870, "a horizontal gap beyond 130 jumps to 130");
    PlatformPlayer hero{};
    hero.position={10,-33};
    hero.body={-20,-130,40,130};
    auto t=camera_target(hero);
    check(t.x==10 && t.y==-98, "camera targets the body centre");
    cam.snap({6400,-2000});
    auto v=camera_view(cam,12800,3000,800,600);
    check(v.x==5600 && v.y==-1500 && v.w==800, "view must stay inside the map centred on the origin");
}

Bytes read(const std::filesystem::path& path) {
    std::ifstream f(path,std::ios::binary);
    if (!f) throw std::runtime_error("cannot read "+path.string());
    return {std::istreambuf_iterator<char>(f),{}};
}

void installed(const std::filesystem::path& data) {
    auto bytes=read(data/"maps"/"map1-1.map");
    auto map=read_map(bytes);
    auto layers=read_scenery_layers(bytes,map);
    check(layers.size()==39, "level-one layer count");
    auto find=[&](const char* name) -> const SceneryLayer& {
        for (const auto& l : layers) if (l.name==name) return l;
        throw std::runtime_error(std::string("missing layer ")+name);
    };
    const auto& sky=find("sky");
    check(sky.scroll_x==0.2f && sky.scroll_y==0.2f && sky.quads.size()==10 && sky.quads[0].sprite.rfind("design1/water/",0)==0,
          "sky backdrop factors or quads");
    const auto& water=find("water");
    check(water.scroll_x==0 && water.scroll_y==0.2f && water.flag46 && water.quads.size()==1, "screen-wide water strip");
    check(find("front").scroll_x==1.4f && find("front2").scroll_y==1.6f, "foreground palm factors");
    check(find("tiles").quads.size()==2418 && find("tiles_border").quads.size()==444, "terrain layers kept in place");
    check(find("decor_back1").quads.size()==128 && find("cloud2").quads.size()==6, "bush and cloud scenery");
    unsigned tilted=0;
    for (const auto& q : find("arrow").quads) tilted+=q.angle!=0;
    check(tilted==5, "rotated sign arrows (four at +45, one at -45)");
    auto scenery=split_scenery(std::move(layers),"player");
    check(scenery.back.size()==9 && scenery.front.size()==4, "level-one scroll groups");
    check(scenery.back.front().scroll_x==0.2f && scenery.front.back().scroll_x==1.6f, "backdrop first, nearest palms last");

    auto broken=map;
    broken.layers[0].end-=2;
    rejects([&]{ read_scenery_layers(bytes,broken); }, "truncated layer scroll property accepted");
}
}

int main(int argc, char** argv) {
    try {
        synthetic();
        if (argc==2) installed(argv[1]);
        else if (argc!=1) throw std::runtime_error("usage: scenery_test [GAME_DATA_DIRECTORY]");
        std::cout<<"Scenery parallax, rotation, grouping and caching checks passed\n";
    } catch (const std::exception& e) {
        std::cerr<<e.what()<<'\n';
        return 1;
    }
}
