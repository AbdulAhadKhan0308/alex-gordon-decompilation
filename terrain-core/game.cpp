#include "game.hpp"

#include <algorithm>
#include <cmath>

namespace ag {
namespace {
constexpr int full_health=4;
// Port choice: the pause between the end of [die] and the respawn is not traced.
constexpr int respawn_delay=50;

Rect hero_box(const PlatformPlayer& p) {
    return {int(std::floor(p.position.x))+p.body.x,int(std::floor(p.position.y))+p.body.y,p.body.w,p.body.h};
}

void respawn(Game& g) {
    respawn_player(g.hero,g.checkpoints.respawn_anchor(g.spawn));
    // Port choice: snap like the camera's lock path rather than scrolling back across the level.
    g.camera.snap(camera_target(g.hero));
}
}

Game open_game(const Bytes& bytes, const Map& map, std::vector<Segment> lines, const GameFiles& files) {
    Game g;
    auto start=standing_player(read_player_spawn(bytes,map),lines,files.cat);
    g.spawn=start.spawn;
    g.hero=platform_player(start,files.cat);
    g.lines=std::move(lines);
    g.map_w=map.width;
    g.map_h=map.height;
    g.loot=read_collectibles(bytes,map,files.bonus);
    g.checkpoints=read_checkpoints(bytes,map,files.checkpoint);
    g.turtles=read_turtles(bytes,map,files.turtle);
    g.exit=read_exit(bytes,map,files.entrance);
    g.scenery=split_scenery(read_scenery_layers(bytes,map),"player",g.map_w,g.map_h);
    g.camera.snap(camera_target(g.hero));
    return g;
}

std::vector<std::string> game_sprite_keys(const Game& g) {
    std::vector<std::string> keys;
    for (const auto& a : g.hero.animations) keys.push_back(a.sprite);
    for (const auto& c : g.loot.items) keys.push_back(c.sprite);
    for (const auto& c : g.loot.drop_styles) keys.push_back(c.sprite);
    if (!g.checkpoints.markers.empty())
        for (const auto& a : g.checkpoints.animations) keys.push_back(a.sprite);
    for (const auto& k : turtle_sprite_keys(g.turtles)) keys.push_back(k);
    for (const auto& k : exit_sprite_keys(g.exit)) keys.push_back(k);
    for (const auto* groups : {&g.scenery.back,&g.scenery.front})
        for (const auto& grp : *groups) for (const auto& seg : grp.segments) {
            for (const auto& t : seg.tiles) keys.push_back(t.sprite);
            for (const auto& q : seg.animated) keys.push_back(q.tile.sprite);
        }
    std::sort(keys.begin(),keys.end());
    keys.erase(std::unique(keys.begin(),keys.end()),keys.end());
    return keys;
}

void step_game(Game& g, int direction, bool jump) {
    auto& p=g.hero;
    if (g.outcome!=Game::playing) {
        // The world keeps moving behind the banner (gate sheen, turtles, scenery).
        step_turtles(g.turtles,g.lines);
        step_exit(g.exit,p);
        step_scenery(g.scenery,{});
        ++g.outcome_ticks;
        ++g.ticks;
        return;
    }
    step_player(p,g.lines,direction,jump);
    step_turtles(g.turtles,g.lines);
    auto hit=touch_turtles(g.turtles,p);
    const auto& tc=g.turtles.config;
    if (hit.stomped) g.loot.drop(hit.at,hit.drops,tc.drop_angle0,tc.drop_angle1,g.turtles.rng);
    if (hit.hurt) {
        g.health=std::max(0,g.health-std::max(1,int(std::lround(tc.damage))));
        if (!g.health) p.dying=true;
    }
    g.camera.follow(camera_target(p));
    auto box=hero_box(p);
    if (!p.dying) {
        g.checkpoints.step(p);
        g.loot.collect(box);
    }
    g.loot.step_loose(g.lines);
    int door=g.exit.state;
    step_exit(g.exit,p);
    // 0x4610e9: as the rock starts to break, the camera shakes for 200 steps at up to 2 px.
    if (door==1 && g.exit.state==2) g.camera.shake(200,2);
    step_scenery(g.scenery,{true,box,p.velocity.x,p.velocity.y});
    if (g.exit.complete) g.outcome=Game::complete;
    // 0x4126b0: after [die] the hero loses a life and restarts at the last Lucky with full health.
    if (p.dying && p.finished && ++g.down_ticks>=respawn_delay) {
        g.down_ticks=0;
        if (--g.lives<=0) { g.lives=0; g.outcome=Game::game_over; }
        else { respawn(g); g.health=full_health; }
    }
    ++g.ticks;
}

void respawn_at_checkpoint(Game& g) {
    if (g.outcome==Game::playing && !g.hero.dying && !g.hero.winning) respawn(g);
}

void draw_game(Image& img, Rect view, Game& g, const LoadSprite& load) {
    SceneryActor actor=[&](Image& out, Rect v, const SceneryQuad& q) { draw_exit(out,v,q,g.exit,load); };
    CollectibleSpriteLookup lookup=[&](const std::string& key) { return std::cref(load(key)); };
    draw_scenery(img,view,g.scenery.back,load,{},actor);
    for (const auto& m : g.checkpoints.markers) {
        const auto& a=g.checkpoints.animations[m.clip];
        draw_player_frame(img,view,m.anchor,load(a.sprite),a.frames,m.phase/1024,a.offset_x,a.offset_y,false);
    }
    draw_turtles(img,view,g.turtles,lookup);
    const auto& p=g.hero;
    if (p.visible() || p.dying) {
        const auto& a=p.clip();
        const auto& strip=load(a.sprite);
        int ox=p.face_left ? 2*p.body.x+p.body.w-strip.w-a.offset_x : a.offset_x;
        draw_player_frame(img,view,p.position,strip,a.frames,std::min(p.phase/1024,a.frames-1),ox,a.offset_y,
                          p.face_left,hero_opacity(g.exit));
    }
    draw_collectibles(img,view,g.loot,lookup,g.ticks);
    draw_scenery(img,view,g.scenery.front,load,{},actor);
}
}
