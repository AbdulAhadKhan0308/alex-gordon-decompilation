#include "game.hpp"
#include "map_reader.hpp"

#include <algorithm>
#include <cmath>
#include <set>

namespace ag {
namespace {
constexpr int full_health=4;
// Port choice: the pause between the end of [die] and the respawn is not traced.
constexpr int respawn_delay=50;

Rect hero_box(const PlatformPlayer& p) {
    return {int(std::floor(p.position.x))+p.body.x,int(std::floor(p.position.y))+p.body.y,p.body.w,p.body.h};
}

void respawn(Game& g) {
    g.platforms.rider=-1;
    respawn_player(g.hero,g.checkpoints.respawn_anchor(g.spawn));
    // Port choice: snap like the camera's lock path rather than scrolling back across the level.
    g.camera.snap(camera_target(g.hero));
}
}

std::vector<std::string> campaign_stages(const Bytes& world) {
    auto map=read_map(world);
    std::set<std::pair<int,int>> ids;
    for (auto b:map.instances) {
        if (map.definitions[b.tag].tag!=211) continue;
        auto props=detail::numeric_properties(world,b);
        if (props.at(164)) continue; // Bonus challenges are not part of the main route.
        int area=int(props.at(160)), stage=int(props.at(161));
        if (area<0 || stage<0 || !ids.emplace(area,stage).second)
            throw std::runtime_error("invalid or duplicate campaign stage");
    }
    if (ids.empty()) throw std::runtime_error("world map contains no campaign stages");
    std::vector<std::string> result;
    for (auto [area,stage]:ids)
        result.push_back(std::to_string(area+1)+"-"+std::to_string(stage+1));
    return result;
}

Game open_game(const Bytes& bytes, const Map& map, std::vector<Segment> lines, const LoadData& load) {
    Game g;
    auto cat=load("objects/hero/cat.ini");
    auto start=standing_player(read_player_spawn(bytes,map),lines,cat);
    g.spawn=start.spawn;
    g.hero=platform_player(start,cat);
    g.lines=std::move(lines);
    g.map_w=map.width;
    g.map_h=map.height;
    g.loot=read_collectibles(bytes,map,load("objects/bonus/bonus.ini"));
    g.checkpoints=read_checkpoints(bytes,map,load("objects/checkpoint/checkpoint.ini"));
    g.enemies=read_enemies(bytes,map,load);
    g.exit=read_exit(bytes,map,load("objects/entrance/entrance.ini"));
    g.climbs=read_climbs(bytes,map,g.lines);
    g.platforms=read_platforms(bytes,map,g.lines);
    auto layers=read_scenery_layers(bytes,map);
    // A horizontal waterline spans the whole level, not just the 800-pixel scenery quad.
    // Lava also has a type-203 border; only the water artwork marks a swimmable surface.
    for (const auto& layer:layers) for (const auto& q:layer.quads)
        if (q.type==203 && q.tile.sprite.find("/water/waterline")!=std::string::npos)
            g.water.surface=q.tile.y+q.tile.oy+16;
    detail::visit_layer_type(bytes,map,"devices",1120,[&](unsigned i,Block) {
        const auto t=detail::read_quad(bytes,map,i);
        g.water.springs.push_back({int(t.x+t.ox),int(t.y+t.oy),int(t.width),int(t.height)});
    });
    if (g.water.submerged()) {
        g.hero.position=g.spawn;
        g.hero.body=g.hero.swim_body;
        g.hero.swimming=true;
        g.hero.grounded=false;
        g.hero.action=Action::swim_idle;
    }
    g.scenery=split_scenery(std::move(layers),"player",g.map_w,g.map_h);
    g.camera.snap(camera_target(g.hero));
    return g;
}

std::vector<std::string> game_sprite_keys(const Game& g) {
    std::vector<std::string> keys;
    for (unsigned i=0;i<g.hero.animations.size();++i) {
        if (i>=unsigned(Action::vertical) && i<=unsigned(Action::tunnel) &&
            std::none_of(g.climbs.begin(),g.climbs.end(),[i](const Climb& c) { return unsigned(c.pose)==i; })) continue;
        if (i>=unsigned(Action::swim) && i<unsigned(Action::vertical) && !g.water.surface && !g.water.submerged()) continue;
        keys.push_back(g.hero.animations[i].sprite);
    }
    for (const auto& c:g.climbs) for (const auto& t:c.pieces) keys.push_back(t.sprite);
    for (const auto& platform:g.platforms.items) {
        keys.push_back(platform.tile.sprite);
        if (platform.kind==Platform::fragile) keys.push_back("objects/crack/crack");
    }
    if (!g.water.springs.empty()) keys.push_back("fx/bubble_big");
    for (const auto& c : g.loot.items) keys.push_back(c.sprite);
    for (const auto& c : g.loot.drop_styles) keys.push_back(c.sprite);
    if (!g.checkpoints.markers.empty())
        for (const auto& a : g.checkpoints.animations) keys.push_back(a.sprite);
    for (const auto& k : enemy_sprite_keys(g.enemies)) keys.push_back(k);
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

void step_game(Game& g, Controls input) {
    auto& p=g.hero;
    if (g.outcome!=Game::playing) {
        // The world keeps moving behind the banner (gate sheen, turtles, scenery).
        step_enemies(g.enemies,g.lines,p);
        step_exit(g.exit,p);
        step_scenery(g.scenery,{});
        ++g.outcome_ticks;
        ++g.ticks;
        return;
    }
    auto fixed=g.lines.size();
    g.platforms.advance(p,g.lines,g.ticks);
    float previous_y=p.position.y;
    step_player(p,g.lines,input,g.water,g.climbs);
    g.platforms.land(p,previous_y);
    g.lines.resize(fixed);
    if (!p.air) g.health=0;
    step_enemies(g.enemies,g.lines,p);
    auto hit=touch_enemies(g.enemies,p,input.boost && (input.x || input.y));
    if (hit.drops) g.loot.drop(hit.at,hit.drops,hit.angle0,hit.angle1,g.enemies.rng);
    if (hit.damage) {
        g.health=std::max(0,g.health-hit.damage);
        if (!g.health) p.dying=true;
    }
    g.camera.follow(camera_target(p));
    auto box=hero_box(p);
    if (!p.dying) {
        g.checkpoints.step(p);
        const auto items=g.loot.collect(box);
        g.lives+=items.lives;
        g.health=std::min(5,g.health+items.hearts);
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

std::vector<int> save_progress(const Game& start, const Game& game) {
    const auto& g=game.outcome==Game::game_over ? start : game;
    std::vector<int> saved={1,int(start.loot.score),start.lives,int(g.loot.score),g.lives,g.health,
                            int(g.checkpoints.current),g.elapsed_ticks(),int(g.outcome)};
    for (const auto& marker:g.checkpoints.markers) saved.push_back(marker.clip!=0);
    for (const auto& item:g.loot.items) if (!item.loose) saved.push_back(item.collected);
    for (const auto& enemy:g.enemies.list) saved.push_back(!enemy.active || enemy.state==16);
    return saved;
}

void restore_progress(Game& start, Game& game, const std::vector<int>& saved) {
    const auto count=start.checkpoints.markers.size();
    if (saved.size()!=9+count+start.loot.items.size()+start.enemies.list.size() ||
        saved[0]!=1 || saved[1]<0 || saved[2]<=0 || saved[3]<saved[1] || saved[4]<=0 ||
        saved[5]<1 || saved[5]>5 || saved[6]<0 || std::size_t(saved[6])>count || saved[7]<0 ||
        (saved[8]!=Game::playing && saved[8]!=Game::complete) ||
        (saved[6] && saved[8+saved[6]]!=1) ||
        !std::all_of(saved.begin()+9,saved.end(),[](int flag) { return flag==0 || flag==1; }))
        throw std::runtime_error("invalid or incompatible level save");
    start.loot.score=unsigned(saved[1]);
    start.lives=saved[2];
    game=start;
    game.loot.score=unsigned(saved[3]);
    game.lives=saved[4];
    game.health=saved[5];
    game.checkpoints.current=unsigned(saved[6]);
    game.ticks=unsigned(saved[7]);
    auto flag=saved.begin()+9;
    for (auto& marker:game.checkpoints.markers) if (*flag++) marker.clip=2;
    for (auto& item:game.loot.items) {
        if (!*flag++) continue;
        item.collected=true;
        game.loot.stars|=item.star_bit;
        if (item.kind==Collectible::coin) ++game.loot.coins;
        if (item.kind==Collectible::coin || item.kind==Collectible::treasure) ++game.loot.treasure;
    }
    for (auto& enemy:game.enemies.list) if (*flag++) enemy.active=false;
    if (game.checkpoints.current) respawn(game);
    if (saved[8]==Game::complete) {
        game.outcome=Game::complete;
        game.outcome_ticks=40;
        game.ticks+=game.outcome_ticks;
        auto& e=game.exit;
        if (e.present) {
            e.state=3;
            e.flag_shown=e.has_flag;
            e.flag_ms=1000;
            e.hero_stage=3;
            e.outro=150;
            e.complete=true;
            game.hero.position={e.door.x+e.door.w/2.f,float(e.door.y+e.door.h)};
            game.hero.winning=true;
            game.camera.snap(camera_target(game.hero));
        }
    }
}

void draw_game(Image& img, Rect view, Game& g, const LoadSprite& load) {
    SceneryActor actor=[&](Image& out, Rect v, const SceneryQuad& q) { draw_exit(out,v,q,g.exit,load); };
    CollectibleSpriteLookup lookup=[&](const std::string& key) { return std::cref(load(key)); };
    draw_scenery(img,view,g.scenery.back,load,{},actor);
    g.platforms.draw(img,view,load);
    if (!g.water.springs.empty()) {
        const auto& bubble=load("fx/bubble_big");
        for (auto r:g.water.springs) {
            for (int i=0;i<8;++i) {
                unsigned age=unsigned((g.ticks+i*13)%104);
                float x=r.x+r.w*(0.5f+0.3f*std::sin((age+i*17)*.12f));
                float y=r.y+r.h*(1-age/104.f);
                draw_player_frame(img,view,{x,y},bubble,1,0,-bubble.w/2,-bubble.h/2,false);
            }
        }
    }
    draw_climbs(img,view,g.climbs,g.hero,load);
    for (const auto& m : g.checkpoints.markers) {
        const auto& a=g.checkpoints.animations[m.clip];
        draw_player_frame(img,view,m.anchor,load(a.sprite),a.frames,m.phase/1024,a.offset_x,a.offset_y,false);
    }
    draw_enemies(img,view,g.enemies,lookup);
    const auto& p=g.hero;
    if (p.visible() || p.dying) {
        const auto& a=p.clip();
        const auto& strip=load(a.sprite);
        int ox=p.face_left ? 2*p.body.x+p.body.w-strip.w-a.offset_x : a.offset_x;
        if (p.action==Action::somersault && a.frames==1) {
            Tile turn{};
            turn.x=p.position.x+ox+strip.w*.5f;
            turn.y=p.position.y+a.offset_y+strip.h*.5f;
            turn.width=float(strip.w); turn.height=float(strip.h);
            turn.ox=-turn.width/2; turn.oy=-turn.height/2;
            turn.flip_x=p.face_left;
            turn.angle=(p.face_left ? 360.f : -360.f)*p.phase/1024;
            turn.diffuse.fill({255,255,255,255});
            draw_shaped(img,view,turn,strip,{},0);
        } else draw_player_frame(img,view,p.position,strip,a.frames,std::min(p.phase/1024,a.frames-1),ox,a.offset_y,
                                 p.face_left,hero_opacity(g.exit));
    }
    draw_collectibles(img,view,g.loot,lookup,g.ticks);
    draw_scenery(img,view,g.scenery.front,load,{},actor);
}
}
