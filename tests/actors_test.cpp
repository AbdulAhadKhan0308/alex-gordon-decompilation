#include "game.hpp"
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

Enemies synthetic() {
    Enemies all;
    auto& c=all.configs[Species::turtle];
    for (auto& a : c.idle) a={"idle",7,-25,-78,70};
    c.move={"move",15,-28,-80,70};
    c.body={-17,-72,34,72};
    c.accel=1; c.max_velocity=0.7f; c.damp=0.9f; c.gravity=0.5f; c.idle_damp=0.5f;
    c.damage=1; c.impulse=3; c.impulse_ticks=24; c.knock_x=8; c.knock_y=8;
    c.drop_min=5; c.drop_delta=7; c.drop_angle0=0; c.drop_angle1=180;
    return all;
}
Enemy turtle(float x, float low, float high, int facing) {
    Enemy t{};
    t.position={x,0}; t.low=low; t.high=high; t.facing=facing;
    t.state=3; t.idle_time=t.first_idle=2000; t.clip=1;
    return t;
}
PlatformPlayer hero_at(Point p) {
    PlatformPlayer h;
    h.body={-20,-130,40,130};
    for (auto& a : h.animations) a={"hero",4,0,0,10};
    h.position=p;
    return h;
}

void guide_contact() {
    Game g;
    g.lines={{-500,0,500,0,1000,3}};
    g.hero=hero_at({-200,0});
    g.guides={{{0,0},"tutorial"}};
    int greetings=0;
    for (int direction:{1,0,-1,1}) {
        for (int i=0;i<80;++i) {
            auto cues=step_game(g,direction,false);
            if (cues.mask&(1u<<SoundCues::guide)) {
                check(g.hint==0,"guide spoke outside its hint zone");
                ++greetings;
            }
        }
    }
    check(g.hint==0 && greetings==1,"lingering or crossing the same guide again must not chatter");
}

void patrol() {
    std::vector<Segment> floor{{-1000,0,1000,0,2000,3}};
    auto all=synthetic();
    all.list={turtle(300,100,300,-1)};
    float lo=1e9f, hi=-1e9f;
    int turns=0, facing=-1;
    for (int i=0;i<3000;++i) {
        step_enemies(all,floor,{});
        const auto& t=all.list[0];
        lo=std::min(lo,t.position.x); hi=std::max(hi,t.position.x);
        if (t.facing!=facing) { ++turns; facing=t.facing; }
        check(std::abs(t.position.y)<0.01f,"turtle left the floor");
    }
    check(lo<101 && lo>96 && hi>299 && hi<304 && turns>=3,"turtle must walk between its MAP 54 bounds");

    // A ledge stops the walk before the bound: the floor ends at x=0, the bound is 500 further.
    std::vector<Segment> ledge{{0,0,400,0,400,3}};
    all.list={turtle(300,-500,300,-1)};
    for (int i=0;i<3000;++i) step_enemies(all,ledge,{});
    check(std::abs(all.list[0].position.y)<0.01f && all.list[0].position.x>15,"turtle walked off a ledge");

    // A wall turns it as well.
    std::vector<Segment> walled{{-1000,0,1000,0,2000,3},{150,-100,150,0,100,3}};
    all.list={turtle(300,-500,300,-1)};
    for (int i=0;i<3000;++i) step_enemies(all,walled,{});
    check(all.list[0].position.x>150+17-1,"turtle passed through a wall");
}

void contact() {
    auto all=synthetic();
    all.list={turtle(0,-100,0,-1)};
    // Feet inside the top 80% of the turtle (top -72, threshold -14.4): a stomp.
    auto h=hero_at({0,-40});
    h.velocity={0,5};
    auto r=touch_enemies(all,h,false);
    check(!r.damage && r.drops>=5 && r.drops<=11,"stomp must stun the turtle and drop 5-11 items");
    check(all.list[0].state==16 && h.velocity.y==2 && h.boost_ticks==24 && h.invulnerable==0,"stomp rebound");
    {
        auto bounced=h;
        std::vector<Segment> none;
        float lowest=bounced.position.y;
        for (int i=0;i<24;++i) { step_player(bounced,none,0,false); lowest=std::min(lowest,bounced.position.y); }
        check(lowest<h.position.y-20,"rebound thrust must lift Alex");
    }
    check(!touch_enemies(all,h,false).drops,"a stunned turtle is harmless");
    for (int i=0;i<400;++i) step_enemies(all,{},h);
    check(!all.list[0].active,"stunned turtle must fall away and deactivate");

    // Feet below the threshold: a side hit from the right pushes Alex right and costs health.
    all.list={turtle(0,-100,0,-1)};
    h=hero_at({30,0});
    r=touch_enemies(all,h,false);
    check(r.damage==1 && !r.drops && h.velocity.x==8 && h.velocity.y==8 && h.invulnerable==100,"side hit knockback");
    check(!touch_enemies(all,h,false).damage,"invulnerable Alex must ignore a second hit");
    std::vector<Segment> floor{{-1000,0,1000,0,2000,3}};
    int hidden=0;
    for (int i=0;i<100;++i) {
        step_player(h,floor,0,false);
        hidden+=!h.visible();
        if (i<10) check(h.action==Action::hurt,"hit pose must play first");
    }
    check(h.invulnerable==0 && h.visible() && hidden>40 && hidden<70,"blinking invulnerability lasts 100 ticks");
    h.position={-30,0};
    check(touch_enemies(all,h,false).damage==1 && h.velocity.x<-7.9f,"left side hit pushes left");
    all.configs[Species::fish]=all.configs[Species::turtle];
    all.list[0].kind=Species::fish;
    h=hero_at({30,0});
    h.swimming=true;
    check(touch_enemies(all,h,false).damage==1 && all.list[0].active,"unboosted contact must cost a heart");
    check(touch_enemies(all,h,true).drops && !all.list[0].active,"boosting must defeat a fish");
}

void platforms() {
    Game g;
    g.hero=hero_at({0,0});
    auto& lift=g.platforms.items.emplace_back();
    lift.kind=Platform::lift;
    lift.tile.ox=-50;
    lift.tile.width=lift.width=100;
    lift.tile.height=20;
    lift.period=100;
    lift.travel={120,-160};
    for (int i=0;i<=100;++i) step_game(g,{});
    check(g.hero.grounded && std::abs(g.hero.position.x-120)<0.01 && std::abs(g.hero.position.y+160)<0.01,
          "a passenger must follow the lift horizontally and vertically");
    step_game(g,{1,0,true});
    check(!g.hero.grounded && g.hero.position.y<-160,"a passenger must be able to jump off");

    g.hero=hero_at({0,0});
    lift.kind=Platform::fragile;
    lift.period=3;
    lift.tile.x=lift.tile.y=0;
    lift.surfaces={{-50,0,50,0,100,8}};
    for (int i=0;i<100;++i) step_game(g,{});
    check(lift.timer==0,"standing on a weak floor must not break it");
    for (int i=0;i<3;++i) {
        step_game(g,{0,0,true});
        for (int j=0;j<100 && !g.hero.grounded;++j) step_game(g,{});
        check(lift.timer==i+1,"each landing must damage the weak floor once");
    }
    for (int i=0;i<20;++i) step_game(g,{});
    check(g.hero.position.y>40 && !g.hero.grounded,"a broken tile must not retain an invisible floor");
}

void devices() {
    Game start;
    start.lines={{-1000,0,1000,0,2000,3}};
    start.hero=hero_at({-120,0});
    auto& box=start.platforms.items.emplace_back();
    box.kind=Platform::crate;
    box.tile.ox=-32;
    box.tile.y=-64;
    box.tile.width=box.width=box.tile.height=64;
    box.period=1;
    start.loot.drop_styles.resize(4);
    Game g=start;
    for (int i=0;i<50;++i) step_game(g,{1});
    check(g.hero.position.x==-52 && g.loot.items.empty(),"walking into a crate must not open it");
    step_game(g,{1,0,true});
    for (int i=0;i<30;++i) step_game(g,{1});
    for (int i=0;i<100 && g.loot.items.empty();++i) step_game(g,{});
    check(!g.loot.items.empty() && g.platforms.items[0].broken() && g.hero.velocity.y<0,
          "a downward impact must break the box, scatter prizes and rebound");
    g.ice_ticks=79;
    auto saved=save_progress(start,g);
    restore_progress(start,g,saved);
    check(g.ice_ticks==79,"continuing must preserve unexpired boots without replenishing them");
    for (int i=0;i<100;++i) step_game(g,{1});
    check(!g.ice_ticks && g.hero.position.x>0 && g.loot.items.empty() && g.loot.treasure==0,
          "a saved broken box must not block the path, drop again or count toward map treasure");
    saved[0]=3;
    saved.erase(saved.begin()+9,saved.begin()+13);
    restore_progress(start,g,saved);
    check(g.platforms.items[0].broken() && !g.ice_ticks,"legacy box flags must survive the timer upgrade");
    saved[0]=2;
    saved.pop_back();
    restore_progress(start,g,saved);
    check(!g.platforms.items[0].broken(),"older checkpoints have no crate flags");

    g=start;
    auto& barrel=g.platforms.items[0];
    barrel.kind=Platform::barrel;
    barrel.tile.ox=barrel.tile.oy=-48;
    barrel.tile.y=-48;
    barrel.origin={0,-48};
    barrel.tile.width=barrel.width=barrel.tile.height=96;
    g.hero=hero_at({0,-96});
    g.enemies=synthetic();
    g.enemies.list={turtle(100,100,200,1)};
    step_game(g,{});
    for (int i=0;i<30;++i) step_game(g,{1});
    check(g.platforms.rider==0 && g.hero.position.x==barrel.tile.x && barrel.tile.x>100 &&
          barrel.tile.angle!=0 && g.enemies.list[0].state==16 && g.health==4,
          "rolling must carry a rider and knock down ground enemies");
    step_game(g,{1,0,true});
    check(g.platforms.rider==-1 && g.hero.position.y<-96,"the rider must be able to jump clear");
    respawn_at_checkpoint(g);
    check(barrel.tile.x==0 && barrel.velocity.x==0,"respawn must put a rolled barrel back");

    g=start;
    g.platforms.items.clear();
    g.platforms.presses.emplace(1,Press{100,200,-205,200,50,40,200,0});
    g.hero=hero_at({150,0});
    for (int i=0;i<50;++i) step_game(g,{});
    check(g.health==3,"a closing press must hurt a trapped player");
    g.hero=hero_at({50,0});
    for (int i=0;i<100;++i) step_game(g,{1});
    check(g.hero.position.x==80,"cannot walk through a lowered press");
    for (int i=0;i<125;++i) step_game(g,{1});
    check(g.hero.position.x>200 && g.health==3,"wait for the press to rise and run under it");
}

void rotating_jump_pad() {
    Game g;
    g.hero=hero_at({0,20});
    g.hero.grounded=false;
    auto& pad=g.platforms.items.emplace_back();
    pad.kind=Platform::rotator;
    pad.tile.ox=-40;
    pad.tile.oy=-48;
    pad.tile.width=80;
    pad.tile.height=96;
    pad.rotation_speed=90;
    pad.period=40;
    pad.impulse.y=-2;
    pad.thrust=3;
    g.platforms.rotator_backs.emplace_back();
    for (int i=0;i<99;++i) step_game(g,{1});
    check(g.hero.rotator==0 && g.hero.position.x==0 && g.hero.velocity.x==0,
          "the spinning pad must hold the player until a new jump");
    step_game(g,{0,0,true});
    for (int i=0;i<8;++i) step_game(g,{});
    check(g.hero.rotator<0 && g.hero.position.x<-70 && g.hero.velocity.x<-8,
          "a quarter turn must send the player left without immediate recapture");
}

void tiptoe() {
    Game g;
    g.lines={{-500,0,500,0,1000,3}};
    g.hero=hero_at({-120,0});
    g.enemies=synthetic();
    auto& cfg=g.enemies.configs[Species::dog];
    cfg=g.enemies.configs.at(Species::turtle);
    cfg.run_speed=1.5f;
    cfg.run_accel=.5f;
    cfg.run_distance=200;
    auto& guard=g.enemies.list.emplace_back(turtle(0,0,100,1));
    guard.kind=Species::dog;
    guard.clip=0;
    for (int i=0;i<250;i++) step_game(g,{1,0,false,true});
    check(!guard.clip && g.hero.position.x>100 && g.health==4 && g.hero.action==Action::walk,
          "quiet walking must get past a sleeping guard");
    step_game(g,{-1});
    check(guard.clip && guard.chasing,"running nearby wakes the guard");
}

void moving_hazards() {
    Game g;
    g.lines={{-400,0,400,0,800,3}};
    g.hero=hero_at({0,0});
    auto& trap=g.traps.sources.emplace_back();
    trap.kind=Trap::icicle;
    trap.tile.width=20; trap.tile.height=40;
    trap.tile.ox=-10; trap.tile.oy=-20;
    trap.tile.y=-220;
    trap.range_x=100; trap.range_y=400;
    trap.gravity=.25f;
    trap.warning=30;
    trap.recharge=100;
    g.traps.timers.resize(1);
    for (int i=0;i<29;++i) step_game(g,{});
    check(g.traps.moving.empty() && g.health==4,"icicle must warn before falling");
    for (int i=0;i<42;++i) step_game(g,{});
    check(g.health==3 && g.traps.moving.empty(),"falling icicle should disappear after one hit");
    for (int i=0;i<59;++i) step_game(g,{1});
    check(g.traps.timers[0]==0,"ice must recharge even when the hero leaves");

    trap.kind=Trap::cone;
    trap.recharge=0;
    g.hero=hero_at({-80,0});
    for (int i=0;i<90;++i) step_game(g,{});
    check(g.traps.moving.size()==1 && g.traps.moving.front().resting,"a cone must stay on the floor");
    g.enemies=synthetic();
    g.enemies.list={turtle(90,90,150,1)};
    for (int i=0;i<38;++i) step_game(g,{1});
    check(g.health==3 && g.enemies.list[0].state==16,"a grounded cone can be kicked through a patrol");
}

void crossing_enemy() {
    Game g;
    g.lines={{-500,0,500,0,1000,3}};
    g.hero=hero_at({0,0});
    auto& cfg=g.enemies.configs[Species::carrier];
    cfg.move=cfg.loaded={"wing",8,0,0,100};
    cfg.body={-44,-44,88,44};
    cfg.max_velocity=5; cfg.accel=.2f; cfg.damp=.95f;
    auto& bird=g.enemies.list.emplace_back();
    bird.kind=Species::carrier;
    bird.state=4;
    bird.position=bird.origin={100,-230};
    bird.idle_time=3000; bird.first_idle=300;
    for (int i=0;i<80 && bird.fall_ticks<2;++i) step_game(g,{});
    check(bird.fall_ticks>=2 && bird.drop.y>bird.position.y && g.health==4,
          "a crossing bird must release above the player, not inflict instant damage");
    for (int i=0;i<100;++i) step_game(g,{});
    check(!bird.fall_ticks && bird.reload>0 && bird.position.x<0 && g.health==3,
          "the bird must fly on while a single falling object hits the stationary player");

    Game start;
    start.enemies.list.emplace_back().kind=Species::carrier;
    start.goal.secrets.emplace_back();
    Game original=start;
    original.goal.secrets[0].found=true;
    auto saved=save_progress(start,original);
    saved[0]=4;
    saved.erase(saved.end()-2);
    restore_progress(start,g,saved);
    check(g.goal.found==1 && g.enemies.list[0].active,
          "older secret flags must not be mistaken for newly tracked crossing enemies");
}

void shake() {
    // 200 steps at 2 px, enveloped by sin(left/total): at most 2*sin(1) px, back to rest at the end.
    FollowCamera cam;
    cam.shake(200,2);
    double peak=0;
    auto still=camera_view(cam,12800,3000,800,600);
    for (int i=0;i<200;++i) {
        cam.follow({0,0});
        peak=std::max({peak,std::abs(cam.shake_x),std::abs(cam.shake_y)});
    }
    check(peak>1 && peak<=2*std::sin(1.0)+1e-9,"shake amplitude");
    auto after=camera_view(cam,12800,3000,800,600);
    check(cam.shake_x==0 && cam.shake_y==0 && after.x==still.x && after.y==still.y && cam.x==0,"shake ends at rest");
}

void swimming() {
    Game game;
    auto& hero=game.hero;
    hero=hero_at({0,64});
    hero.standing_body=hero.body;
    hero.swim_body={-56,-67,130,40};
    hero.grounded=false;
    game.water.surface=0;
    game.spawn={0,-100};
    for (int i=0;i<60;++i) step_game(game,{1,1});
    check(hero.swimming && hero.body.h==40 && !hero.grounded && hero.position.y>125 && hero.air<hero.full_air,
          "dives need a swim body, independent vertical steering and oxygen");
    step_game(game,{1,0,true});
    check(hero.swimming,"jump escaped from deep water");
    game.water.springs.push_back({int(hero.position.x),int(hero.position.y)-50,10,10});
    step_game(game,{});
    check(hero.air==hero.full_air,"overlapping a spring must refill air");
    game.water.springs.clear();
    for (int i=0;i<100;++i) step_game(game,{0,-1});
    check(hero.swimming && hero.position.y>=47 && hero.position.y<50 && hero.air==hero.full_air,
          "swimming up must stop at the surface");
    game.lines={{80,-32,-80,-32,160,3}};
    hero.position.x=0;
    step_game(game,{0,0,true});
    check(hero.swimming,"a low ceiling must prevent a standing jump");
    game.lines.clear();
    step_game(game,{0,0,true});
    check(!hero.swimming && hero.body.h==130 && hero.velocity.y<0,"a clear surface allows a jump");

    game.water.surface.reset();
    game.water.submerged=true;
    game.water.springs={{500,0,30,180}};
    step_game(game,{});
    hero.air=2;
    step_game(game,{1,0,false,true});
    check(hero.dying && !game.health,"running out of air must start the loss of one life");
    for (int i=0;i<100;++i) step_game(game,{});
    check(game.lives==2 && game.health==4 && !hero.dying && hero.swimming && hero.air>3900,
          "underwater retry must restore air, movement and health");
}

Bytes read(const std::filesystem::path& path) {
    std::ifstream f(path,std::ios::binary);
    if (!f) throw std::runtime_error("cannot read "+path.string());
    return {std::istreambuf_iterator<char>(f),{}};
}

void rope_grip(const std::filesystem::path& data,const PlatformPlayer& hero) {
    Game g;
    g.hero=hero;
    auto& p=g.hero;
    p.grip=0;
    p.grounded=false;
    p.velocity.x=2.5f;
    for (auto pose:{Action::horizontal,Action::slide}) {
        p.action=pose;
        g.climbs={{pose,{-320,0},{320,pose==Action::slide ? 160.f : 0.f},{}}};
        auto& rope=g.climbs.front();
        for (int x=-320;x<=320;x+=16) {
            auto& piece=rope.pieces.emplace_back();
            piece.sprite="rope";
            piece.x=float(x);
            piece.y=rope.height(piece.x);
            piece.width=18; piece.height=9;
            piece.ox=-9; piece.oy=-4.5f;
            piece.diffuse.fill({255,255,255,255});
        }
        Image line(18,9);
        line.pixels.assign(18*9,{0,0,255,255});
        auto name=std::filesystem::path(p.clip().sprite).filename().string();
        auto mask=decode_tga(read(data/"objects"/"hero"/"normal"/("_"+name+".tga")));
        for (auto& pixel:mask.pixels) pixel.a=pixel.r;
        float height=rope.height(0);
        Rect view{-64,int(height)-20,128,80};
        auto load=[&](const std::string& key) -> const Image& { return key=="rope" ? line : mask; };
        p.position={0,height+114};
        Image bare(view.w,view.h);
        draw_climbs(bare,view,g.climbs,p,load);
        int grip=0;
        for (int y=0;y<bare.h;++y) if (bare.pixels[y*bare.w+64].b) grip=y-4;
        check(grip>=42 && grip<=48,"the occupied rope must dip beneath the player's weight");
        for (int i=0;i<p.clip().frames;i++) {
            p.phase=i*1024;
            p.face_left=(i%2)!=0;
            // Test both the initial catch tolerance and the settled grip.
            p.position={0,height+114+(i==0 ? 7 : 0)};
            Image out(view.w,view.h);
            draw_game(out,view,g,load);
            auto first=std::find_if(out.pixels.begin(),out.pixels.end(),[](Pixel c){return c.r>=100;});
            int top=int(first-out.pixels.begin())/out.w;
            int overlap=0;
            for (std::size_t k=0;k<out.pixels.size();++k) if (bare.pixels[k].b && out.pixels[k].r>=100) ++overlap;
            check(overlap>=8 && top>=grip-11 && top<=grip,
                  "the loaded rope must dip to the supporting fist, not cross the face");
        }
    }
}

void installed(const std::filesystem::path& data) {
    auto bytes=read(data/"maps"/"map1-1.map");
    auto map=read_map(bytes);
    auto lines=read_wrf(read(data/"maps"/"map1-1.wrf"));
    auto load=[&](const std::string& path){ return read(data/path); };
    for (const char* stage:{"1-8","2-10","5-9"}) {
        auto stem=data/"maps"/(std::string("map")+stage);
        auto file=read(stem.replace_extension(".map"));
        auto bonus=open_game(file,read_map(file),read_wrf(read(stem.replace_extension(".wrf"))),load);
        check(bonus.goal.required==(bonus.water.submerged ? 100u : 20u) && bonus.goal.seconds>0,
              "a timed challenge without a door must have its actual treasure target");
    }
    auto turtles=read_enemies(bytes,map,load);
    check(turtles.list.size()==5,"level one has five turtles");
    const auto& first=turtles.list[0];
    check(first.position.x==-3865 && first.position.y==-162 && first.low==-4065 && first.high==-3865 && first.facing==-1,
          "MAP 54 = -200 patrols left of the anchor");
    const auto& last=turtles.list[4];
    check(last.position.x==4531 && last.low==4531 && last.high==4631 && last.facing==1,"positive range patrols right");
    const auto& cfg=turtles.configs.at(Species::turtle);
    check(cfg.impulse_ticks==24 && cfg.move.frames==15 && cfg.body.h==72,"turtle.ini");
    check(enemy_sprite_keys(turtles).size()==5,"turtle sprite keys");
    for (int i=0;i<1000;++i) step_enemies(turtles,lines,{});
    for (const auto& t : turtles.list)
        check(t.active && t.position.x>=t.low-3 && t.position.x<=t.high+3,"installed turtle left its patrol");

    // Coins thrown by a stomp land on the floor and count toward money only.
    auto loot=read_collectibles(bytes,map,read(data/"objects"/"bonus"/"bonus.ini"));
    auto placed=loot.items.size();
    std::uint32_t rng=1;
    loot.drop({5800,-120},8,0,180,rng);
    check(loot.items.size()==placed+8,"eight coins dropped");
    for (int i=0;i<400;++i) loot.step_loose(lines);
    for (auto i=placed;i<loot.items.size();++i) {
        const auto& c=loot.items[i];
        check(std::abs(c.y+c.body.y+c.body.h-(-33))<1 && std::abs(c.vx)<0.05f && std::abs(c.x-5800)<300,
              "dropped coin must rest on the floor near the stomp");
    }
    auto coins=loot.coins, score=loot.score;
    for (auto i=placed;i<loot.items.size();++i) {
        const auto& c=loot.items[i];
        loot.collect({int(c.x)-1,int(c.y)-1,2,2});
    }
    check(loot.coins==coins && loot.score>=score+80,"dropped coins add money, not the placed-coin tally");

    auto exit=read_exit(bytes,map,read(data/"objects"/"entrance"/"entrance.ini"));
    check(exit.present && exit.door.x==5696 && exit.door.y==-520 && exit.door.w==576 && exit.door.h==494,"door quad");
    check(exit.has_flag && exit.pole.x==6208 && exit.pole.y==-280 && exit.flag.frames==16 && exit.flag.duration_ticks==70,
          "flagstick and [flag]");
    check(exit.radius==8 && exit.eye0.x==285 && exit.eye1.x==357 && exit_sprite_keys(exit).size()==17,"entrance.ini");
    Image art(576,494);
    apply_mask(art,read(data/"objects"/"entrance"/"_door.tga"));
    use_door_art(exit,art);
    check(exit.cells_total==785 && exit.cells_left==785,"the door's 32 x 32 grid has 785 solid cells (0x460b00)");

    auto cat=read(data/"objects"/"hero"/"cat.ini");
    auto hero=platform_player(standing_player(read_player_spawn(bytes,map),lines,cat),cat);
    rope_grip(data,hero);
    respawn_player(hero,{5600,-33});
    step_exit(exit,hero);
    check(std::abs(std::hypot(exit.look.x,exit.look.y)-8)<0.01f && exit.look.x<0,"pupils lean toward Alex");
    int ticks=0, trigger=-1, broken=-1, gate=-1;
    std::size_t rocks=0, rays=0;
    float stop=0;
    while (!exit.complete && ticks<2000) {
        step_player(hero,lines,1,false);
        step_exit(exit,hero);
        ++ticks;
        if (trigger<0 && exit.state==1) { trigger=ticks; stop=hero.position.x; check(hero.winning,"contact starts the win"); }
        if (broken<0 && exit.state==2) broken=ticks;
        if (gate<0 && exit.state==3) gate=ticks;
        if (exit.state==2) {
            rocks=std::max(rocks,exit.level.live.size());
            rays=std::max(rays,exit.own.live.size());
        }
    }
    check(trigger>0 && stop+20>=5984 && stop+20<5984+10,"flag starts when Alex reaches the door's centre line");
    check(broken-trigger==100,"the flag rises for 1 s before the door breaks");
    check(gate-broken==182,"785 cells at five per tick plus a 250 ms fade: the gate appears 182 ticks later");
    check(rocks>500 && rays>100,"each released cell sends out rock, dust and spark particles and a light ray");
    check(exit.complete && hero.action==Action::win && hero.finished && hero_opacity(exit)==0,"wave, fade and complete");
    check(hero.position.x-stop<40,"input is locked during the exit");

    // Four side hits empty the hearts; after [die] Alex loses a life and restarts with four hearts.
    auto game=open_game(bytes,map,lines,load);
    auto keys=game_sprite_keys(game);
    for (const char* k : {"objects/turtle/run","objects/entrance/door_eyes","objects/entrance/blink","fx/water_caustics2",
                          "objects/bonus/coin_big","objects/hero/normal/victory","objects/hero/normal/death"})
        check(std::find(keys.begin(),keys.end(),k)!=keys.end(),"Play sprite key missing");
    for (int life=3; life>0; --life) {
        int guard=0, lost=0;
        while (game.lives==life && guard++<3000) {
            if (!game.hero.dying && game.hero.invulnerable==0) {
                const auto& t=game.enemies.list[1];
                respawn_player(game.hero,{t.position.x+30,t.position.y});
            }
            int before=game.health;
            step_game(game,0,false);
            if (game.lives==life) lost+=before-game.health;
        }
        check(lost==4 && game.lives==life-1,"each life must take four turtle hits");
        if (life>1)
            check(game.health==4 && !game.hero.dying && game.hero.position.x==-5831 && game.outcome==Game::playing,
                  "a lost life respawns at the start with four hearts");
    }
    check(game.outcome==Game::game_over && game.lives==0,"the third lost life ends the game");
    auto still=game.hero.position;
    step_game(game,1,true);
    check(game.hero.position.x==still.x && game.outcome_ticks==1,"input is ignored after game over");
}
}

int main(int argc,char** argv) {
    try {
        patrol();
        guide_contact();
        contact();
        shake();
        swimming();
        platforms();
        devices();
        rotating_jump_pad();
        tiptoe();
        moving_hazards();
        crossing_enemy();
        if (argc==2) installed(argv[1]);
        else if (argc!=1) throw std::runtime_error("usage: actors_test [GAME_DATA_DIRECTORY]");
        std::cout<<"Turtle patrol, stomp, side hit, coin drop and level exit checks passed\n";
    } catch (const std::exception& e) { std::cerr<<e.what()<<'\n'; return 1; }
}
