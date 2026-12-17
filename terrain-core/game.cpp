#include "game.hpp"
#include "map_reader.hpp"
#include "animation_ini.hpp"

#include <algorithm>
#include <cmath>
#include <set>
#include <stdexcept>

namespace ag {
const std::array<std::string,SoundCues::count> SoundCues::files{
    "hero_jump0","hero_double_jump","hero_land","hero_water_drop","hero_water_attack","hero_air_warn",
    "hero_air_charge","hero_swim0","hero_damage0","hero_death","hero_win","checkpoint","secret",
    "bonus_coin_sm","bonus_coin_bg","bonus_diamond","bonus_star","bonus_life","bonus_health",
    "bonus_freeze","bonus_sleep","bonus_lava","bonus_ice","box","hero_kick","jumpad_1",
    "win_flag","win_start_destr","win_finish_destr","hero_rope0","tutorial_speech2"
};

namespace {
constexpr int full_health=4;
constexpr int enemy_effect_time=1000, boots_time=2000;
constexpr int save_version=5;
// Port choice: the pause between the end of [die] and the respawn is not traced.
constexpr int respawn_delay=50;

Rect hero_box(const PlatformPlayer& p) {
    return {int(std::floor(p.position.x))+p.body.x,int(std::floor(p.position.y))+p.body.y,p.body.w,p.body.h};
}

void respawn(Game& g) {
    g.platforms.rider=-1;
    for (auto& t:g.platforms.items) {
        if (t.kind==Platform::single_use) t.timer=0;
        if (t.kind==Platform::barrel) {
            t.timer=0;
            t.velocity={};
            t.tile.x=t.origin.x;
            t.tile.y=t.origin.y;
            t.tile.angle=0;
        }
    }
    respawn_player(g.hero,g.checkpoints.respawn_anchor(g.spawn));
    // Port choice: snap like the camera's lock path rather than scrolling back across the level.
    g.camera.snap(camera_target(g.hero));
}

bool overlaps(Rect a,Rect b) {
    return a.x<b.x+b.w && b.x<a.x+a.w && a.y<b.y+b.h && b.y<a.y+a.h;
}

Rect box_of(const Tile& t) {
    return {int(t.x+t.ox),int(t.y+t.oy),int(t.width),int(t.height)};
}

void read_zones(Game& g,const Bytes& bytes,const Map& map,const LoadData& load) {
    g.water.submerged=map.environment==2;
    g.lava=map.environment==13;
    g.goal.seconds=int(map.time_limit);
    bool catapults=false;
    for (unsigned i=0;i<map.instances.size();++i) {
        auto b=map.instances[i];
        switch (map.definitions[b.tag].tag) {
            case 206: g.hazards.push_back(detail::read_quad(bytes,map,i)); break;
            case 209: catapults=true; break;
            case 212: g.goal.secrets.push_back({box_of(detail::read_quad(bytes,map,i))}); break;
            case 1126: g.fall_zones.push_back(box_of(detail::read_quad(bytes,map,i))); break;
            case 1120: g.water.springs.push_back(box_of(detail::read_quad(bytes,map,i))); break;
            case 207: {
                detail::Reader r(bytes,b.payload,b.end);
                r.skip(30);
                std::string key;
                while (!r.done()) {
                    auto p=detail::property(r);
                    if (p.id==97) { p.expect(9); key=p.text; }
                }
                if (key.empty()) throw std::runtime_error("missing tutorial reference");
                g.guides.push_back({detail::placed_anchor(bytes,b,i,"checkpoints"),key});
                break;
            }
        }
    }
    if (map.collect_all) {
        // The catapult challenge asks for 20 coins rather than every possible pickup.
        g.goal.required=catapults ? 20 : g.loot.total_treasure;
        if (!g.goal.required || g.goal.required>g.loot.total_treasure)
            throw std::runtime_error("invalid treasure target");
    }
    if (!g.guides.empty()) {
        detail::AnimationIni ini(load("objects/tutorial/tutorial.ini"),"tutorial",{"default","idle","speak1"});
        auto animation=[&](const char* name) {
            return Animation{sprite_key(ini.value("name",name)),ini.integer("frames",name,1),
                ini.integer("sprx",name),ini.integer("spry",name),ini.integer("time",name,10)/10};
        };
        g.guide_idle=animation("idle");
        g.guide_talk=animation("speak1");
    }
}

void check_zones(Game& g,Rect box,bool crushed) {
    auto& p=g.hero;
    g.hint=-1;
    if (p.dying || p.winning) return;
    for (unsigned i=0;i<g.guides.size();++i) {
        auto at=g.guides[i].anchor;
        if (overlaps(box,{int(at.x)-100,int(at.y)-90,200,180})) g.hint=int(i);
    }
    for (auto& secret:g.goal.secrets) if (!secret.found && overlaps(box,secret.area)) {
        secret.found=true;
        ++g.goal.found;
    }
    for (auto zone:g.fall_zones) if (overlaps(box,zone)) {
        g.outcome=Game::failed;
        return;
    }
    bool damage=crushed || (g.lava && !g.lava_ticks && box.y+box.h>0);
    for (const auto& tile:g.hazards) {
        if (g.lava_ticks && g.lava) continue;
        auto area=box_of(tile);
        if (overlaps(box,area)) { damage=true; break; }
    }
    if (damage && hit_player(p,{0,-5}) && --g.health<=0) p.dying=true;
}
}

WorldRoute world_route(const Bytes& world) {
    auto map=read_map(world);
    std::set<std::pair<int,int>> ids;
    WorldRoute route;
    for (auto b:map.instances) {
        auto type=map.definitions[b.tag].tag;
        if (type!=211 && type!=200) continue;
        detail::Reader reader(world,b.payload,b.end);
        reader.skip(30);
        std::string layer,hint;
        while (!reader.done()) {
            auto p=detail::property(reader);
            if (p.id==51) { p.expect(9); layer=p.text; }
            if (p.id==163) { p.expect(9); hint=p.text; }
        }
        if (type==200 && layer!="small_dot1") continue;
        auto props=detail::numeric_properties(world,b);
        int x=int(props.at(39))+map.width/2, y=int(props.at(40))+map.height/2;
        if (type==200) {
            route.dots.insert(route.dots.end(),{x,y});
            continue;
        }
        int area=int(props.at(160)), stage=int(props.at(161));
        if (area<0 || stage<0 || area>=99 || stage>=99 || !ids.emplace(area,stage).second)
            throw std::runtime_error("invalid or duplicate campaign stage");
        if (hint.find_first_not_of("abcdefghijklmnopqrstuvwxyz0123456789_-")!=std::string::npos)
            throw std::runtime_error("invalid stage hint key");
        int cost=int(props.at(162));
        bool bonus=props.at(164)!=0;
        if (cost<0 || cost>255 || (!bonus && cost)) throw std::runtime_error("invalid bonus stage price");
        route.stops.push_back({area+1,stage+1,x,y,bonus,cost,hint});
    }
    if (std::none_of(route.stops.begin(),route.stops.end(),[](const MapStop& s){return !s.bonus;}))
        throw std::runtime_error("world map contains no campaign stages");
    std::sort(route.stops.begin(),route.stops.end(),[](const MapStop& a,const MapStop& b){
        return a.area==b.area ? a.stage<b.stage : a.area<b.area;
    });
    return route;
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
    g.traps=read_traps(bytes,map);
    read_zones(g,bytes,map,load);
    auto layers=read_scenery_layers(bytes,map);
    // A horizontal waterline spans the whole level, not just the 800-pixel scenery quad.
    // Lava also has a type-203 border; only the water artwork marks a swimmable surface.
    for (const auto& layer:layers) for (const auto& q:layer.quads)
        if (q.type==203 && q.tile.sprite.find("/water/waterline")!=std::string::npos)
            g.water.surface=q.tile.y+q.tile.oy+16;
    if (g.water.submerged) {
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
        if (i==unsigned(Action::walk) && !g.enemies.configs.count(Species::dog)) continue;
        if (i>=unsigned(Action::vertical) && i<=unsigned(Action::tunnel) &&
            std::none_of(g.climbs.begin(),g.climbs.end(),[i](const Climb& c) { return unsigned(c.pose)==i; })) continue;
        if (i>=unsigned(Action::swim) && i<unsigned(Action::vertical) && !g.water.surface && !g.water.submerged) continue;
        keys.push_back(g.hero.animations[i].sprite);
    }
    for (const auto& c:g.climbs) for (const auto& t:c.pieces) keys.push_back(t.sprite);
    for (const auto& t:g.platforms.rotator_backs) keys.push_back(t.sprite);
    for (const auto& platform:g.platforms.items) {
        keys.push_back(platform.tile.sprite);
        if (platform.kind==Platform::fragile) keys.push_back("objects/crack/crack");
        if (platform.kind==Platform::crate || platform.kind==Platform::barrel)
            for (const auto& sprite:g.platforms.debris.styles.front().sprites) keys.push_back(sprite);
    }
    if (!g.water.springs.empty()) keys.push_back("fx/bubble_big");
    if (!g.guides.empty()) {
        keys.push_back(g.guide_idle.sprite);
        keys.push_back(g.guide_talk.sprite);
    }
    for (const auto& hazard:g.hazards) keys.push_back(hazard.sprite);
    for (const auto& trap:g.traps.sources) keys.push_back(trap.tile.sprite);
    for (const auto& c : g.loot.items) keys.push_back(c.sprite);
    for (const auto& c : g.loot.drop_styles) keys.push_back(c.sprite);
    if (!g.checkpoints.markers.empty())
        for (const auto& a : g.checkpoints.animations) keys.push_back(a.sprite);
    for (const auto& k : enemy_sprite_keys(g.enemies)) keys.push_back(k);
    for (const auto& k : exit_sprite_keys(g.exit)) keys.push_back(k);
    for (const auto* groups : {&g.scenery.back,&g.scenery.front})
        for (const auto& grp : *groups) for (const auto& seg : grp.segments) {
            for (const auto& t : seg.tiles) keys.push_back(t.sprite);
            for (const auto& q : seg.animated) {
                keys.push_back(q.tile.sprite);
                if (q.type==205) keys.push_back(q.stream.texture);
            }
        }
    std::sort(keys.begin(),keys.end());
    keys.erase(std::unique(keys.begin(),keys.end()),keys.end());
    return keys;
}

SoundCues step_game(Game& g, Controls input) {
    SoundCues cues;
    auto& p=g.hero;
    if (g.outcome!=Game::playing) {
        // The world keeps moving behind the banner (gate sheen, turtles, scenery).
        step_enemies(g.enemies,g.lines,p);
        step_exit(g.exit,p);
        step_scenery(g.scenery,{});
        ++g.outcome_ticks;
        ++g.ticks;
        return cues;
    }
    auto fixed=g.lines.size();
    int seated=p.rotator;
    bool crushed=g.platforms.advance(p,g.lines,g.ticks,input);
    if (seated>=0 && p.rotator<0) cues.add(SoundCues::pad);
    float previous_y=p.position.y;
    int air=p.air, health=g.health, grip=p.grip, jumping=p.jump_ticks;
    bool wet=p.swimming, grounded=p.grounded;
    auto pose=p.action;
    p.ice_boots=g.ice_ticks>0;
    p.sneaking=input.boost && p.grounded && !input.jump && !p.swimming && g.enemies.configs.count(Species::dog);
    step_player(p,g.lines,input,g.water,g.climbs);
    if (input.jump && p.jump_ticks>0 && p.jump_ticks>=jumping)
        cues.add(p.rolling ? SoundCues::double_jump : SoundCues::jump);
    if (grip<0 && p.grip>=0) cues.add(SoundCues::rope);
    if (p.swimming && !p.dying) {
        if (!wet) cues.add(SoundCues::splash);
        else if (p.action==Action::swim_boost && pose!=p.action) cues.add(SoundCues::boost);
        else if (p.action==Action::swim && g.ticks%30==0) cues.add(SoundCues::swim);
        if (p.air<=PlatformPlayer::full_air/5 && g.ticks%50==0) cues.add(SoundCues::low_air);
        if (p.air==PlatformPlayer::full_air && air<p.air-100) cues.add(SoundCues::refill);
    }
    int thrust=p.boost_ticks;
    auto box_drop=g.platforms.land(p,previous_y);
    if (box_drop) {
        cues.add(SoundCues::box);
        g.loot.drop(*box_drop,5+g.enemies.rand15()%5,60,120,g.enemies.rng);
    } else if (p.boost_ticks>thrust) cues.add(SoundCues::pad);
    else if (!grounded && p.grounded && !p.dying) cues.add(SoundCues::land);
    g.lines.resize(fixed);
    if (!p.air) g.health=0;
    if (g.freeze_ticks) --g.freeze_ticks;
    if (g.sleep_ticks) --g.sleep_ticks;
    if (g.lava_ticks) --g.lava_ticks;
    if (g.ice_ticks) --g.ice_ticks;
    if (!g.freeze_ticks && !g.sleep_ticks) step_enemies(g.enemies,g.lines,p);
    for (const auto& t:g.platforms.items)
        if (t.kind==Platform::barrel && !t.broken() && std::abs(t.velocity.x)>1)
            knock_down_enemies(g.enemies,box_of(t.tile));
    if (g.traps.step(p,g.enemies,g.lines) && --g.health<=0) p.dying=true;
    auto hit=g.sleep_ticks ? EnemyContact{} : touch_enemies(g.enemies,p,input.boost && (input.x || input.y));
    if (hit.drops) {
        cues.add(SoundCues::stomp);
        g.loot.drop(hit.at,hit.drops,hit.angle0,hit.angle1,g.enemies.rng);
    }
    if (hit.damage) {
        g.health=std::max(0,g.health-hit.damage);
        if (!g.health) p.dying=true;
    }
    g.camera.follow(camera_target(p));
    auto box=hero_box(p);
    auto secrets=g.goal.found;
    check_zones(g,box,crushed);
    if (g.hint>=0 && !g.guides[g.hint].greeted) {
        g.guides[g.hint].greeted=true;
        cues.add(SoundCues::guide);
    }
    if (g.health<health) cues.add(p.dying ? SoundCues::death : SoundCues::hit);
    if (g.goal.notice_ticks>0) --g.goal.notice_ticks;
    if (g.goal.found!=secrets) {
        cues.add(SoundCues::secret);
        g.goal.notice_ticks=180;
    }
    if (g.outcome==Game::failed) return cues;
    if (!p.dying) {
        auto marker=g.checkpoints.current;
        g.checkpoints.step(p);
        if (g.checkpoints.current!=marker) cues.add(SoundCues::checkpoint);
        const auto items=g.loot.collect(box);
        g.lives+=items.lives;
        g.health=std::min(5,g.health+items.hearts);
        if (items.coin_value) cues.add(items.coin_value>=50 ? SoundCues::big_coin : SoundCues::small_coin);
        if (items.valuable) cues.add(SoundCues::treasure);
        if (items.star) cues.add(SoundCues::star);
        if (items.lives) cues.add(SoundCues::life);
        if (items.hearts) cues.add(SoundCues::heart);
        if (items.freeze) { g.freeze_ticks=enemy_effect_time; cues.add(SoundCues::freeze); }
        if (items.sleep) { g.sleep_ticks=enemy_effect_time; cues.add(SoundCues::sleep); }
        if (items.lava) { g.lava_ticks=boots_time; cues.add(SoundCues::lava); }
        if (items.ice) { g.ice_ticks=boots_time; cues.add(SoundCues::ice); }
    }
    g.loot.step_loose(g.lines);
    int door=g.exit.state;
    step_exit(g.exit,p);
    // 0x4610e9: as the rock starts to break, the camera shakes for 200 steps at up to 2 px.
    if (door==0 && g.exit.state==1) cues.add(SoundCues::flag);
    if (door==1 && g.exit.state==2) { g.camera.shake(200,2); cues.add(SoundCues::opening); }
    if (door==2 && g.exit.state==3) cues.add(SoundCues::opened);
    step_scenery(g.scenery,{true,box,p.velocity.x,p.velocity.y});
    if (g.exit.complete) g.outcome=Game::complete;
    if (g.goal.required && g.loot.treasure>=g.goal.required &&
        g.goal.found==g.goal.secrets.size() && !p.dying) g.outcome=Game::complete;
    if (g.outcome==Game::complete) cues.add(SoundCues::win);
    if (g.goal.seconds && !p.winning && g.outcome==Game::playing &&
        (g.ticks+1>=std::uint64_t(g.goal.seconds)*100 || p.dying)) g.outcome=Game::failed;
    // 0x4126b0: after [die] the hero loses a life and restarts at the last Lucky with full health.
    if (p.dying && p.finished && ++g.down_ticks>=respawn_delay) {
        g.down_ticks=0;
        if (--g.lives<=0) { g.lives=0; g.outcome=Game::game_over; }
        else { respawn(g); g.health=full_health; }
    }
    ++g.ticks;
    return cues;
}

void respawn_at_checkpoint(Game& g) {
    if (g.outcome==Game::playing && !g.hero.dying && !g.hero.winning) respawn(g);
}

std::vector<int> save_progress(const Game& start, const Game& game) {
    const auto& g=game.outcome==Game::game_over || game.outcome==Game::failed ? start : game;
    std::vector<int> saved={save_version,int(start.loot.score),start.lives,int(g.loot.score),g.lives,g.health,
                            int(g.checkpoints.current),g.elapsed_ticks(),int(g.outcome),
                            g.freeze_ticks,g.sleep_ticks,g.lava_ticks,g.ice_ticks};
    for (const auto& marker:g.checkpoints.markers) saved.push_back(marker.clip!=0);
    for (const auto& item:g.loot.items) if (!item.loose) saved.push_back(item.collected);
    for (const auto& enemy:g.enemies.list) saved.push_back(!enemy.active || enemy.state==16);
    for (const auto& zone:g.goal.secrets) saved.push_back(zone.found);
    for (const auto& t:g.platforms.items) if (t.persistent(saved[0])) saved.push_back(t.broken());
    return saved;
}

void restore_progress(Game& start, Game& game, const std::vector<int>& saved) {
    const auto count=start.checkpoints.markers.size();
    if (saved.empty() || saved[0]<1 || saved[0]>save_version) throw std::runtime_error("unsupported level save version");
    const std::size_t flags=saved[0]>=4 ? 13 : 9;
    // Crossing actors were added after the earlier enemy flags. Don't read secret flags as enemies.
    auto has_flag=[&](const Enemy& e) { return saved[0]>=5 || e.kind<=Species::mine; };
    std::size_t expected=flags+count+start.loot.items.size();
    for (const auto& enemy:start.enemies.list) if (has_flag(enemy)) ++expected;
    if (saved[0]>=2) expected+=start.goal.secrets.size();
    for (const auto& t:start.platforms.items) if (t.persistent(saved[0])) ++expected;
    if (saved.size()!=expected ||
        saved[1]<0 || saved[2]<=0 || saved[3]<saved[1] || saved[4]<=0 ||
        saved[5]<1 || saved[5]>5 || saved[6]<0 || std::size_t(saved[6])>count || saved[7]<0 ||
        (saved[8]!=Game::playing && saved[8]!=Game::complete) ||
        (saved[6] && saved[flags+saved[6]-1]!=1) ||
        (saved[0]>=4 && (saved[9]<0 || saved[9]>enemy_effect_time || saved[10]<0 || saved[10]>enemy_effect_time ||
                          saved[11]<0 || saved[11]>boots_time || saved[12]<0 || saved[12]>boots_time)) ||
        !std::all_of(saved.begin()+flags,saved.end(),[](int flag) { return flag==0 || flag==1; }))
        throw std::runtime_error("invalid or incompatible level save");
    start.loot.score=unsigned(saved[1]);
    start.lives=saved[2];
    game=start;
    game.loot.score=unsigned(saved[3]);
    game.lives=saved[4];
    game.health=saved[5];
    game.checkpoints.current=unsigned(saved[6]);
    game.ticks=unsigned(saved[7]);
    if (saved[0]>=4) {
        game.freeze_ticks=saved[9];
        game.sleep_ticks=saved[10];
        game.lava_ticks=saved[11];
        game.ice_ticks=saved[12];
    }
    auto flag=saved.begin()+flags;
    for (auto& marker:game.checkpoints.markers) if (*flag++) marker.clip=2;
    for (auto& item:game.loot.items) {
        if (!*flag++) continue;
        item.collected=true;
        game.loot.stars|=item.star_bit;
        if (item.kind==Collectible::coin) ++game.loot.coins;
        if (item.kind==Collectible::coin || item.kind==Collectible::treasure) ++game.loot.treasure;
    }
    for (auto& enemy:game.enemies.list) if (has_flag(enemy) && *flag++) enemy.active=false;
    if (saved[0]>=2) {
        for (auto& zone:game.goal.secrets) if (*flag++) {
            zone.found=true;
            ++game.goal.found;
        }
        for (auto& t:game.platforms.items) if (t.persistent(saved[0]) && *flag++) t.timer=t.period;
    }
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
    SceneryActor actor=[&](Image& out, Rect v, const SceneryQuad& q) {
        if (q.type==1110) {
            auto tile=q.tile;
            tile.y+=g.platforms.presses.at(tile.instance).extension(g.ticks);
            draw_tiles(out,v,{tile},load);
        } else draw_exit(out,v,q,g.exit,load);
    };
    CollectibleSpriteLookup lookup=[&](const std::string& key) { return std::cref(load(key)); };
    draw_scenery(img,view,g.scenery.back,load,{},actor);
    draw_tiles(img,view,g.hazards,load);
    for (unsigned i=0;i<g.guides.size();++i) {
        const auto& a=int(i)==g.hint ? g.guide_talk : g.guide_idle;
        int frame=int((g.ticks%a.duration_ticks)*a.frames/a.duration_ticks);
        draw_player_frame(img,view,g.guides[i].anchor,load(a.sprite),a.frames,frame,a.offset_x,a.offset_y,false);
    }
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
    g.traps.draw(img,view,load);
    const auto& p=g.hero;
    if (p.visible() || p.dying) {
        const auto& a=p.clip();
        const auto& strip=load(a.sprite);
        int ox=p.face_left ? 2*p.body.x+p.body.w-strip.w-a.offset_x : a.offset_x;
        if (p.rotator>=0) {
            const auto& carrier=g.platforms.items.at(p.rotator).tile;
            int height=strip.h/a.frames;
            if (height<=0 || strip.h%a.frames) throw std::runtime_error("invalid seated animation strip");
            thread_local Image frame(1,1);
            frame.w=strip.w;
            frame.h=height;
            frame.pixels.assign(strip.pixels.begin(),strip.pixels.begin()+std::size_t(strip.w)*height);
            Tile seat{};
            seat.x=carrier.x; seat.y=carrier.y;
            seat.width=float(strip.w); seat.height=float(height);
            seat.ox=float(ox); seat.oy=a.offset_y-p.body.y-p.body.h*.5f;
            seat.angle=carrier.angle; seat.flip_x=p.face_left;
            seat.diffuse.fill({255,255,255,255});
            draw_shaped(img,view,seat,frame,{},0);
        } else if (p.action==Action::somersault && a.frames==1) {
            Tile turn{};
            turn.x=p.position.x+ox+strip.w*.5f;
            turn.y=p.position.y+a.offset_y+strip.h*.5f;
            turn.width=float(strip.w); turn.height=float(strip.h);
            turn.ox=-turn.width/2; turn.oy=-turn.height/2;
            turn.flip_x=p.face_left;
            turn.angle=(p.face_left ? 360.f : -360.f)*p.phase/1024;
            turn.diffuse.fill({255,255,255,255});
            draw_shaped(img,view,turn,strip,{},0);
        } else {
            Point anchor=p.position;
            int frame=std::min(p.phase/1024,a.frames-1);
            if (p.grip>=0 && (p.action==Action::horizontal || p.action==Action::slide)) {
                // The grab probe is inside the body. The supporting fist is near the top of the strip.
                const auto& rope=g.climbs.at(p.grip);
                int hand=p.action==Action::horizontal ? 8 : 6;
                anchor.y=rope.height(p.position.x)+rope.sag(p.position.x)-hand-a.offset_y;
                if (p.action==Action::horizontal && !p.velocity.x) frame=0;
            }
            draw_player_frame(img,view,anchor,strip,a.frames,frame,ox,a.offset_y,p.face_left,hero_opacity(g.exit));
        }
    }
    g.platforms.draw_rotators(img,view,load);
    draw_collectibles(img,view,g.loot,lookup,g.ticks);
    draw_scenery(img,view,g.scenery.front,load,{},actor);
}
}
