#include "player.hpp"
#include <algorithm>
#include <cmath>
#include <iostream>
#include <stdexcept>

using namespace ag;
namespace {
void check(bool condition) { if (!condition) throw std::runtime_error("terrain test failed"); }
template<class F> void rejects(F f) {
    try { f(); } catch (const std::runtime_error&) { return; }
    throw std::runtime_error("malformed input accepted");
}
}
int main() {
    Bytes map{'M','A','P','_','V','3','.','0',4};
    map.resize(209);
    map.insert(map.end(), {1,0, 6,0,0,0,200,0, 1,0,0,0, 6,0,0,0,0,0, 0,0});
    check(read_map(map).instances.at(0).payload==227);
    auto bad=map; bad[225]=1;
    rejects([&]{ read_map(bad); });
    bad=map; bad[211]=255;
    rejects([&]{ read_map(bad); });
    map.push_back(0);
    rejects([&]{ read_map(map); });
    rejects([]{ read_wrf({3,255,255,255,255}); });

    Image color(2,2);
    for (auto& p : color.pixels) p={120,80,40,255};
    Bytes mask(18);
    mask[2]=3; mask[12]=2; mask[14]=2; mask[16]=8;
    mask.insert(mask.end(),{127,255,0,65});
    apply_mask(color,mask);
    check(color.pixels[0].a==0 && color.pixels[1].a==65 && color.pixels[2].a==127);
    Tile tile{};
    tile.x=-9; tile.y=5; tile.ox=-1; tile.oy=-1; tile.width=2; tile.height=2; tile.flip_x=true;
    tile.diffuse.fill({255,255,255,255});
    auto adjacent=tile; adjacent.x+=2;
    auto view=bounds({tile,adjacent});
    check(view.x==-10 && view.y==4 && view.w==4 && view.h==2);
    auto out=render({tile,adjacent},view,[&](const std::string&) -> const Image& { return color; });
    check(out.pixels[0].a==65 && out.pixels[1].a==0 && out.pixels[2].a==65 &&
          out.pixels[4].a==255 && out.pixels[5].a==127 && out.pixels[0].r==120);
    mask.pop_back();
    rejects([&]{ apply_mask(color,mask); });
    mask.resize(18);
    mask[2]=2; mask[16]=32; mask[17]=32;
    for (auto n:{0,91,255,172}) mask.insert(mask.end(),{std::uint8_t(n),std::uint8_t(n),std::uint8_t(n),255});
    apply_mask(color,mask);
    check(!color.pixels[0].a && color.pixels[1].a==91 && color.pixels[3].a==172);
    mask[19]=1;
    rejects([&]{ apply_mask(color,mask); });
    const std::string ini="[default]\nbbx=-2\nbby=-9\nbbxs=4\nbbys=10\n"
                          "[stand]\nname=DATA\\Hero\\Still.tga\nframes=2\nsprx=-2\nspry=-8\n";
    const Bytes config(ini.begin(),ini.end());
    std::vector<Segment> lines{{-10,20,10,20,20,1},{-5,-4,5,-4,10,3},
                               {-5,3,5,3,10,0x13},{-5,8,5,8,10,3}};
    auto player=standing_player({0,0},lines,config);
    check(player.floor_index==3 && player.rest.y==7 && player.sprite=="hero/still");
    check(standing_player(player.rest,lines,config).rest.y==7);
    rejects([&]{ standing_player({30,0},lines,config); });
    PlatformPlayer runner{};
    runner.body={-2,-10,4,10};
    for (auto& a : runner.animations) a={"test",3,0,0,9};
    std::vector<Segment> arena{{-200,0,200,0,400,3},{12,-50,12,0,50,3}};
    for (int i=0;i<20;i++) step_player(runner,arena,1,false);
    check(runner.position.x==10 && runner.position.y==0 && runner.grounded);
    step_player(runner,arena,-1,false);
    check(runner.position.x==9 && runner.face_left);
    arena.push_back({-100,-100,100,-100,200,2});
    for (int i=0;i<110;i++) step_player(runner,arena,0,i==0);
    check(runner.position.y==-100 && runner.grounded && runner.velocity.y==0);
    auto dropping=runner;
    for (int i=0;i<50;++i) step_player(dropping,arena,{0,1},{});
    check(dropping.grounded && std::abs(dropping.position.y)<0.001);
    step_player(runner,arena,-1,true);
    check(runner.face_left && runner.jump_ticks>0);
    respawn_player(runner,{8,-105});
    check(runner.position.x==8 && runner.position.y==-105 && runner.velocity.x==0 && runner.velocity.y==0 &&
          runner.jump_ticks==0 && runner.direction==0 && runner.phase==0 && !runner.face_left &&
          runner.action==Action::stand && !runner.grounded);
    for (int i=0;i<12;i++) step_player(runner,arena,0,false);
    check(runner.grounded && runner.position.x==8 && runner.position.y==-100);
    for (int i=0;i<42;++i) step_player(runner,arena,0,i==0);
    step_player(runner,arena,0,true);
    check(runner.action==Action::somersault && runner.velocity.y<0);
    auto second=runner;
    step_player(runner,arena,0,true);
    step_player(second,arena,0,false);
    check(runner.velocity.y==second.velocity.y && runner.jump_ticks==second.jump_ticks);
    for (int i=0;i<40;++i) step_player(runner,arena,0,false);
    check(runner.position.y<-460);

    // Level 1's first slope (WRF 11-13): flat, 37 degrees down to the right, flat. Near x=-4400 float
    // rounding exceeded the old time-based contact tolerance, so Alex froze or dropped through the slope.
    std::vector<Segment> hill{{-4928,-273,-4544,-273,384,3},{-4544,-273,-4288,-81,320,3},{-4288,-81,-3712,-81,576,3}};
    auto ground=[](double x) { return x<-4544 ? -273. : x>-4288 ? -81. : -273+(x+4544)*0.75; };
    PlatformPlayer alex{};
    alex.body={-20,-130,40,130};
    for (auto& a : alex.animations) a={"test",3,0,0,9};
    // The box bottom rests on the highest ground beneath it: the uphill corner on a slope.
    auto clear=[&](const PlatformPlayer& p) {
        return p.position.y<=std::min(ground(p.position.x-20),ground(p.position.x+20))+0.01;
    };
    respawn_player(alex,{-4600,-273});
    float mark=alex.position.x;
    for (int i=1;i<=150;i++) {
        step_player(alex,hill,1,false);
        check(clear(alex));
        if (i%10==0) { check(alex.position.x>mark+20); mark=alex.position.x; }
    }
    check(alex.position.x>-4200 && std::abs(alex.position.y+81)<0.01 && alex.grounded);
    for (int i=0;i<200;i++) { step_player(alex,hill,-1,false); check(clear(alex)); }
    check(alex.position.x<-4600 && std::abs(alex.position.y+273)<0.01);
    // Standing still, Alex slides down (the hero's friction is zero, 0x4114f0) and stops on the flat.
    respawn_player(alex,{-4400,float(ground(-4420)-1)});
    for (int i=0;i<300;i++) { step_player(alex,hill,0,false); check(clear(alex)); }
    check(alex.position.x>-4300 && std::abs(alex.position.y+81)<0.01 && std::abs(alex.velocity.x)<0.01);
    // A box 5 px inside the slope is pushed back out along its normal, as Game.exe's response does.
    respawn_player(alex,{-4400,float(ground(-4420)+5)});
    step_player(alex,hill,0,false);
    check(clear(alex) && alex.grounded);
    Image sequence(2,4), mirrored(2,2);
    sequence.pixels[4]={17,0,0,255};
    sequence.pixels[5]={91,0,0,255};
    draw_player_frame(mirrored,{8,9,2,2},{10,11},sequence,2,1,-2,-2,true);
    check(mirrored.pixels[0].r==91 && mirrored.pixels[1].r==17);
    std::cout<<"Map, terrain, player placement, facing, walls, slopes and one-way landings passed\n";
}
