#include "scenery.hpp"
#include "camera.hpp"

#include <algorithm>
#include <cmath>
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
SceneryQuad still(float x, float y, float w, float h) { SceneryQuad q; q.tile=quad(x,y,w,h); return q; }

void lights_and_streams() {
    Image art(2,1), backdrop(2,1);
    art.pixels={{0,0,0,255},{200,120,10,128}};
    backdrop.pixels.assign(2,{180,60,50,255});
    auto light=still(0,0,2,1);
    light.tile.light=true;
    auto stage=split_scenery({{"back",1,1,false,{light}},{"player",1,1,false,{}}},"player");
    draw_scenery(backdrop,{0,0,2,1},stage.back,[&](const std::string&) -> const Image& { return art; });
    check(backdrop.pixels[0].r==180 && backdrop.pixels[1].r==255 && backdrop.pixels[1].g==120,
          "a light must add masked color without painting its black background");

    Image mask(1,2),flow(1,2);
    mask.pixels={{50,50,50,255},{50,50,50,0}};
    flow.pixels={{10,0,0,255},{90,0,0,255}};
    auto waterfall=still(0,0,1,2);
    waterfall.type=205;
    waterfall.stream={"pattern",1,1,20,255};
    stage=split_scenery({{"player",1,1,false,{}},{"stream",1,1,false,{waterfall}}},"player");
    auto load=[&](const std::string& name) -> const Image& { return name=="pattern" ? flow : mask; };
    Image before(1,2),after(1,2);
    draw_scenery(before,{0,0,1,2},stage.front,load);
    step_scenery(stage,{});
    draw_scenery(after,{0,0,1,2},stage.front,load);
    check(before.pixels[0].r==10 && after.pixels[0].r==90 && !after.pixels[1].a && mask.pixels[0].r==50,
          "a waterfall must scroll without moving the mask or modifying shared textures");
}

void synthetic() {
    Rect camera{100,200,800,600};
    check(same(layer_view(1,1,camera),camera), "factor 1 must follow the world camera");
    check(same(layer_view(0,0,camera),{-400,-300,800,600}), "factor 0 must stay screen-fixed around the origin");
    check(same(layer_view(0.2f,0.2f,camera),{-300,-200,800,600}), "parallax must scale the camera center");

    auto wide=split_scenery({{"back",.1f,.1f,false,{still(-866,-300,1600,600)}},
                             {"gradient",0,1,false,{still(-401,0,800,10)}},
                             {"player",1,1,false,{}}},"player");
    Image fill(1,1),phone(1200,554);
    fill.pixels[0]={10,50,80,255};
    draw_scenery(phone,{-5000,-277,1200,554},wide.back,[&](const std::string&) -> const Image& {return fill;});
    check(phone.pixels.front().a==255 && phone.pixels.back().a==255,"wide camera exposes the edge of the distant sky");
    fill.pixels[0]={50,0,180,255};
    draw_scenery(phone,{-5000,-277,1200,554},wide.back,[&](const std::string&) -> const Image& {return fill;});
    check(phone.pixels[277*1200].b==180 && phone.pixels[278*1200-1].b==180,
          "screen-space water tint must reach both sides on a wide phone");
    auto tint=split_scenery({{"player",1,1,false,{}},{"water",0,1,false,{still(-401,-100,800,200)}}},"player");
    int reads=0;
    auto sample=[&](const std::string&) -> const Image& { ++reads; return fill; };
    draw_scenery(phone,{-5000,-277,1200,554},tint.front,sample);
    int loaded=reads;
    draw_scenery(phone,{-4900,-270,1200,554},tint.front,sample);
    check(loaded>0 && loaded==reads,"scrolling horizontally must not repaint a fixed wide gradient");
    Image original(800,600);
    draw_scenery(original,{-4300,-300,800,600},tint.front,sample);
    check(original.pixels[300*800].b==180 && !original.pixels[301*800-1].a,
          "rotating back from wide mode must restore the original strip origin and width");

    // A 2x1 strip rotated +90 degrees about its anchor turns counter-clockwise on a y-down screen.
    Image strip(2,1);
    strip.pixels[0]={200,0,0,255};
    strip.pixels[1]={0,0,200,255};
    auto out=render({quad(0,0,2,1,90)},{-2,-2,4,4},[&](const std::string&) -> const Image& { return strip; });
    check(out.pixels[1*4+2].r==200 && out.pixels[0*4+2].b==200, "rotated texel order, pivot or direction");
    check(out.pixels[2*4+2].a==0 && out.pixels[2*4+3].a==0 && out.pixels[2*4+1].a==0, "unrotated or clockwise position drawn");

    // Shifting only the top edge shears the quad: the bottom row stays, the top row moves.
    Image column(1,2), sheared(4,2);
    column.pixels[0]={200,0,0,255};
    column.pixels[1]={0,200,0,255};
    draw_shaped(sheared,{0,0,4,2},quad(0,0,1,2),column,{2,0},0);
    check(sheared.pixels[1*4+0].g==200 && sheared.pixels[0*4+1].r==200 && sheared.pixels[0*4+0].a==0,
          "top-edge sway must move the top row and keep the bottom row");
    Tile flipped=quad(0,0,1,2);
    flipped.flip_y=true;
    Image swapped(4,2);
    draw_shaped(swapped,{0,0,4,2},flipped,column,{2,0},0);
    check(swapped.pixels[0*4+0].g==200 && swapped.pixels[1*4+1].a!=0 && swapped.pixels[1*4+0].a==0,
          "a vertically flipped definition must move its bottom edge instead");

    std::vector<SceneryLayer> layers(5);
    layers[0]={"sky",0.2f,0.2f,false,{still(0,0,1,1)}};
    layers[1]={"empty",0.5f,0.5f,false,{}};
    layers[2]={"back",0.2f,0.2f,false,{still(1,0,1,1)}};
    layers[3]={"player",1,1,false,{}};
    layers[4]={"front",1.4f,1.4f,false,{still(0,0,1,1)}};
    SceneryQuad bush=still(5,5,1,1);
    bush.type=204;
    layers[2].quads.push_back(bush);
    layers[2].quads.push_back(still(6,5,1,1));
    auto scenery=split_scenery(layers,"player");
    check(scenery.back.size()==1 && scenery.front.size()==1 && scenery.back[0].layers.size()==2,
          "same-factor layers must merge, and the actor layer must split back from front");
    const auto& segments=scenery.back[0].segments;
    check(segments.size()==3 && segments[0].tiles.size()==2 && segments[1].animated.size()==1 && segments[2].tiles.size()==1,
          "animated quads must split static runs while keeping draw order");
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
    auto counted=[&](const std::string&) -> const Image& { ++loads; return solid; };
    std::vector<SceneryGroup> groups(1,{1,1,{"tiles"},{}});
    groups[0].segments.emplace_back();
    groups[0].segments[0].tiles.assign(8,quad(-10,-10,400,40));
    groups[0].segments[0].cache=true;
    Image frame(4,4);
    draw_scenery(frame,{0,0,4,4},groups,counted);
    int first=loads;
    draw_scenery(frame,{20,0,4,4},groups,counted);
    check(first>0 && loads==first && frame.pixels[0].g==20, "small camera moves must reuse the cached layer");
    draw_scenery(frame,{100,0,4,4},groups,counted);
    check(loads>first, "leaving the cached margin must re-render the group");

    // Past 24 px the cache is shifted and only the exposed strips are drawn; along a camera path that must
    // match a fresh render pixel for pixel, including tints, repeats, flips and transparent texels.
    Image texture(16,16);
    for (int i=0;i<256;++i)
        texture.pixels[i]={std::uint8_t(i),std::uint8_t(255-i),std::uint8_t(i*7),std::uint8_t(i%3 ? 255-i/2 : 0)};
    auto textured=[&](const std::string&) -> const Image& { return texture; };
    auto layer=[&] {
        std::vector<SceneryGroup> g(1,{1,1,{"tiles"},{}});
        auto& s=g[0].segments.emplace_back();
        for (int k=0;k<10;++k) {
            auto t=quad(-200+k*53.f,-90+k*17.f,61,47);
            t.repeat=k%2; t.flip_x=k%3==0; t.flip_y=k%4==0;
            t.diffuse[2]={200,100,255,180}; t.additive[1]={9,0,30,0};
            s.tiles.push_back(t);
        }
        s.cache=true;
        return g;
    };
    auto moving=layer();
    for (auto [x,y] : {std::pair{0,0},{30,5},{-11,60},{-41,-70},{300,20},{290,25},{-300,-300}}) {
        Image shifted(120,90), fresh(120,90);
        draw_scenery(shifted,{x,y,120,90},moving,textured);
        auto again=layer();
        draw_scenery(fresh,{x,y,120,90},again,textured);
        check(std::equal(shifted.pixels.begin(),shifted.pixels.end(),fresh.pixels.begin(),
                         [](Pixel a, Pixel b) { return a.r==b.r && a.g==b.g && a.b==b.b && a.a==b.a; }),
              "a shifted cache must match a fresh render");
    }

    // Sway: one full cycle every 2P ms; the spring pushes a bush away from the hero and settles back.
    Scenery world;
    world.map_w=12800; world.map_h=3000;
    world.back.push_back({1,1,{"decor"},{}});
    world.back[0].segments.emplace_back();
    SceneryQuad grass=still(0,0,10,10);
    grass.type=204;
    grass.sway={0,0,0,0,0,20,5,0.5f,0.5f,0.1f,0.01f,0.92f};
    world.back[0].segments[0].animated.push_back(grass);
    HeroContact hero{true,{-30,0,40,10},2,0};
    for (int i=0;i<40;++i) step_scenery(world,hero);
    auto& pushed=world.back[0].segments[0].animated[0].sway;
    check(pushed.sx>0.5f && pushed.sx<=20, "a hero on the left must push the bush to the right");
    for (int i=0;i<2000;++i) step_scenery(world,{});
    check(std::abs(pushed.sx)<0.05f && std::abs(pushed.vx)<0.01f, "the spring must settle once the hero leaves");

    // Clouds drift by MAP 124/100 per tick and wrap past the farthest reachable view.
    Scenery sky;
    sky.map_w=12800; sky.map_h=3000;
    sky.back.push_back({0.27f,0.27f,{"cloud2"},{}});
    sky.back[0].segments.emplace_back();
    SceneryQuad cloud=still(2000,0,100,50);
    cloud.type=213;
    cloud.drift_x=0.2f;
    sky.back[0].segments[0].animated.push_back(cloud);
    step_scenery(sky,{});
    check(std::abs(sky.back[0].segments[0].animated[0].tile.x-2000.2f)<1e-3, "cloud drift per tick");
    for (int i=0;i<200;++i) step_scenery(sky,{});
    float wrapped=sky.back[0].segments[0].animated[0].tile.x;
    check(wrapped<-2000 && wrapped>-2200, "cloud must wrap to the left edge at (6400-400)*0.27+400");

    // Caustics multiply the scene by 2 x texture x tint / 255^2, and leave empty pixels empty.
    Image water(1,1), scene(2,1);
    water.pixels[0]={160,128,255,255};
    scene.pixels[0]={100,100,200,255};
    SceneryQuad light=still(-1,0,800,600);
    light.type=1127;
    light.caustic={15000,150,0.7f,0.5f};
    light.tile.diffuse.fill({255,255,255,255});
    std::vector<SceneryGroup> lit(1,{0,1,{"caustic1"},{}});
    lit[0].segments.emplace_back();
    lit[0].segments[0].animated.push_back(light);
    draw_scenery(scene,{-1,0,2,1},lit,[&](const std::string&) -> const Image& { return water; });
    check(scene.pixels[0].r==125 && scene.pixels[0].g==100 && scene.pixels[0].b==255 && scene.pixels[1].a==0,
          "modulate-2x caustic blend");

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
    PlatformPlayer player{};
    player.position={10,-33};
    player.body={-20,-130,40,130};
    auto t=camera_target(player);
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
    check(sky.scroll_x==0.2f && sky.scroll_y==0.2f && sky.quads.size()==10 && sky.quads[0].tile.sprite.rfind("design1/water/",0)==0,
          "sky backdrop factors or quads");
    const auto& water=find("water");
    check(water.scroll_x==0 && water.scroll_y==0.2f && water.flag46 && water.quads.size()==1 &&
          water.quads[0].type==201 && water.quads[0].wave.near_factor==1, "sea plane and its near factor");
    check(find("front").scroll_x==1.4f && find("front2").scroll_y==1.6f, "foreground palm factors");
    check(find("tiles").quads.size()==2418 && find("tiles_border").quads.size()==444, "terrain layers kept in place");
    check(find("decor_back1").quads.size()==129 && find("cloud2").quads.size()==6, "bush and cloud scenery");
    auto holds=[&](const char* name, unsigned type) {
        const auto& qs=find(name).quads;
        return std::count_if(qs.begin(),qs.end(),[&](const SceneryQuad& q){ return q.type==type && q.animated(); })==1;
    };
    check(holds("decor_back1",1105) && holds("decor_front3",1106), "exit door and flagstick keep their layer slots");
    unsigned tilted=0;
    for (const auto& q : find("arrow").quads) tilted+=q.tile.angle!=0;
    check(tilted==5, "rotated sign arrows (four at +45, one at -45)");
    unsigned bushes=0, springy=0;
    for (const auto& l : layers) for (const auto& q : l.quads) if (q.type==204) {
        ++bushes;
        springy+=q.sway.max_x!=0 || q.sway.max_y!=0;
    }
    check(bushes==148 && springy>0 && springy<148, "all 148 swaying bushes, some of them springy");
    const auto& cloud=find("cloud2").quads[0];
    check(cloud.type==213 && std::abs(cloud.drift_x-0.2f)<1e-6, "cloud2 drifts 20 units per second");
    const auto& caustic=find("caustic1").quads;
    check(caustic.size()==2 && caustic[0].type==1127 && caustic[0].tile.sprite=="fx/water_caustics2" &&
          caustic[0].caustic.period==15000 && caustic[0].caustic.radius==150, "caustic settings");
    auto scenery=split_scenery(std::move(layers),"player",map.width,map.height);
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
        lights_and_streams();
        if (argc==2) installed(argv[1]);
        else if (argc!=1) throw std::runtime_error("usage: scenery_test [GAME_DATA_DIRECTORY]");
        std::cout<<"Scenery parallax, rotation, sway, drift, caustic, grouping and caching checks passed\n";
    } catch (const std::exception& e) {
        std::cerr<<e.what()<<'\n';
        return 1;
    }
}
