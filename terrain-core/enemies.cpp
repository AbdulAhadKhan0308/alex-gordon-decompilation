#include "enemies.hpp"
#include "animation_ini.hpp"
#include "map_reader.hpp"

#include <algorithm>
#include <cmath>
#include <stdexcept>

namespace ag {
namespace {
Animation clip(const detail::AnimationIni& ini, const char* section) {
    Animation a{sprite_key(ini.value("name",section)),ini.integer("frames",section,1,32767),
                ini.integer("sprx",section),ini.integer("spry",section),ini.integer("time",section,10,32767)/10};
    return a;
}
float real(const detail::AnimationIni& ini, const char* key, const char* section) {
    const auto& text=ini.value(key,section);
    std::size_t used=0;
    float v=std::stof(text,&used);
    if (used!=text.size() || !std::isfinite(v) || std::abs(v)>10000)
        throw std::runtime_error(std::string("invalid enemy value: ")+key);
    return v;
}

// 0x440580 / 0x440700: a wall just ahead, or no floor within 72 units below the next step.
bool blocked(const Enemy& t, const EnemyConfig& c, const std::vector<Segment>& lines) {
    Point probe{t.position.x,t.position.y-2}, step{t.facing*c.max_velocity,0};
    move_body(probe,step,c.body,lines);
    if (std::abs(probe.x-t.position.x)<c.max_velocity/2) return true;
    double x=t.position.x+t.facing*(c.body.w/2.0+2.8), top=t.position.y-4, bottom=t.position.y+72;
    for (const auto& s : lines) {
        if ((s.tag & 0x10) || s.x1==s.x2) continue;
        double lo=std::min(s.x1,s.x2), hi=std::max(s.x1,s.x2);
        if (x<lo || x>hi) continue;
        double y=s.y1+(x-s.x1)*(double(s.y2)-s.y1)/(double(s.x2)-s.x1);
        if (y>=top && y<=bottom) return false;
    }
    return true;
}

void pick_idle(Enemies& all, Enemy& t) { t.clip=1+unsigned(all.rand15()%3); t.phase=0; }

void stun(Enemy& t) {
    if (t.kind>Species::leopard) { t.active=false; return; }
    t.state=16;
    t.velocity={0,-10};
    t.stunned_ticks=0;
}

EnemyConfig config(Species kind,const LoadData& load) {
    static const char* names[]={"dog/dog","panda/panda","hiena/hiena","archer/archer","hippo/hippo",
        "beaver/beaver","hedgehog/hedgehog","turtle/turtle","bars/bars","fish/fish","shark/shark","fly_bird/fly_bird",
        "fish/jump_fish","fly_bird/kamikaze","mine/mine","ride_bomb/ride_bomb","ride_bomb/ride_bird","fish/ride_fish"};
    const auto* name=names[unsigned(kind)];
    detail::AnimationIni ini(load(std::string("objects/")+name+".ini"),name,
        {"default","sleep","idle","idle0","idle1","idle2","idle3","move","run","swim",
         "fly_empty","fly_bomb","param","damage","drop_item"});
    EnemyConfig c;
    const char* bounds=kind==Species::mine ? "idle" : "default";
    c.body={ini.integer("bbx",bounds),ini.integer("bby",bounds),
            ini.integer("bbxs",bounds,1),ini.integer("bbys",bounds,1)};
    if (kind==Species::mine) {
        c.move=clip(ini,"idle");
        c.damage=1;
        c.knock_x=c.knock_y=6;
        return c;
    }
    if (kind<=Species::leopard) {
        c.idle={clip(ini,"sleep"),clip(ini,"idle0"),clip(ini,kind==Species::dog ? "idle0" : "idle1"),
                clip(ini,kind==Species::dog ? "idle0" : kind==Species::leopard ? "idle3" : "idle2")};
        c.move=clip(ini,"move");
        c.accel=real(ini,"accel","param");
        c.max_velocity=real(ini,"max_velocity","param");
        c.damp=real(ini,"damp","param");
        c.gravity=real(ini,"gravity","param");
        c.idle_damp=real(ini,"idle_damp","param");
        if (kind==Species::panda || kind==Species::dog || kind==Species::hiena) {
            c.run=clip(ini,"run");
            c.run_distance=real(ini,"run_dist","param");
            c.run_accel=real(ini,"run_accel","param");
            c.run_speed=real(ini,"max_run_velocity","param");
            c.run_damp=real(ini,"run_damp","param");
        }
    } else if (kind>Species::mine) {
        c.move=clip(ini,"fly_empty");
        c.max_velocity=real(ini,"start_velocity","param");
        c.accel=real(ini,"start_accel","param");
        c.damp=real(ini,"idle_damp","param");
        if (kind==Species::carrier) {
            c.loaded=clip(ini,"fly_bomb");
            c.cargo=sprite_key(ini.value("bomb","param"));
        }
    } else {
        c.move=clip(ini,"swim");
        c.max_velocity=real(ini,"max_velocity_x","param");
        c.run_distance=real(ini,"attack_dist","param");
        c.run_speed=real(ini,"max_boost_x","param");
    }
    if (c.max_velocity<=0 || c.run_speed<0) throw std::runtime_error("invalid patrol speed");
    c.damage=real(ini,"coll_damage","damage"); c.impulse=real(ini,"impulse_vel","damage");
    c.impulse_ticks=ini.integer("impulse_time","damage",0,32767)*100/1000-1;
    c.knock_x=real(ini,"damage_vel_x","damage"); c.knock_y=real(ini,"damage_vel_y","damage");
    c.drop_min=ini.integer("min","drop_item",0,100); c.drop_delta=ini.integer("delta","drop_item",0,100);
    c.drop_angle0=ini.integer("a0","drop_item",-360,360); c.drop_angle1=ini.integer("a1","drop_item",-360,360);
    return c;
}

const Animation& current(const Enemy& t,const EnemyConfig& c) {
    if (t.kind==Species::carrier && !t.reload) return c.loaded;
    if (t.chasing && !c.run.sprite.empty()) return c.run;
    return t.state==4 ? c.move : c.idle[t.clip];
}

void fly_past(Enemy& t,const EnemyConfig& c,const PlatformPlayer& hero,const std::vector<Segment>& lines) {
    if (t.fall_ticks) {
        Point fall{0,std::min(12.f,.25f*t.fall_ticks)};
        if (move_body(t.drop,fall,{-12,-12,24,24},lines) || ++t.fall_ticks>120)
            t.fall_ticks=0;
    }
    if (t.reload) --t.reload;
    t.timer=(t.timer+10)%t.idle_time;
    t.position.y=t.origin.y+t.excursion.y*std::sin(6.2831853f*t.timer/t.idle_time);
    if (!t.chasing && std::abs(t.position.x-hero.position.x)<350 && std::abs(t.position.y-hero.position.y)<390) {
        t.chasing=true;
        t.facing=t.position.x>hero.position.x ? -1 : 1;
    }
    if (t.chasing) {
        t.velocity.x=std::min(c.max_velocity,t.velocity.x*c.damp+c.accel);
        t.position.x+=t.velocity.x*t.facing;
        if ((t.position.x-t.origin.x)*t.facing>510) {
            t.facing=-t.facing;
            t.velocity.x=0;
        }
    }
    if (t.kind==Species::carrier && !t.reload && !t.fall_ticks && std::abs(t.position.x-hero.position.x)<30 &&
        hero.position.y>t.position.y && hero.position.y<t.position.y+400) {
        t.drop=t.position;
        t.fall_ticks=1;
        t.reload=t.first_idle;
    }
}

void drift(Enemy& t,const EnemyConfig& c,const PlatformPlayer& hero) {
    t.timer=(t.timer+10)%t.idle_time;
    float wave=std::sin(6.2831853f*t.timer/t.idle_time);
    t.position.y=t.origin.y+t.excursion.y*wave;
    if (t.kind==Species::mine) {
        t.position.x=t.origin.x+t.excursion.x*wave;
        return;
    }
    float dx=hero.position.x-t.position.x;
    if (t.kind==Species::jumping_fish && std::abs(dx)<160) t.position.y-=std::max(0.f,wave)*200;
    if (t.kind==Species::shark && hero.swimming && std::abs(dx)<c.run_distance) {
        t.facing=dx<0 ? -1 : 1;
        t.chasing=true;
    } else t.chasing=false;
    if (t.low==t.high) { t.facing=dx<0 ? -1 : 1; return; }
    t.position.x=std::clamp(t.position.x+t.facing*(t.chasing ? c.run_speed : c.max_velocity),t.low,t.high);
    if (t.position.x==t.low || t.position.x==t.high) t.facing=-t.facing;
}
}

Enemies read_enemies(const Bytes& bytes,const Map& map,const LoadData& load) {
    Enemies all;
    for (auto type:{1107u,1119u,1124u,1122u})
    detail::visit_layer_type(bytes,map,"enemy",type,[&](unsigned index,Block b) {
        auto p=detail::numeric_properties(bytes,b);
        Enemy t{};
        if (type==1107) {
            int id=int(p.at(145));
            if (id<0 || id>8) throw std::runtime_error("unknown walking enemy");
            t.kind=Species(id);
        } else if (type==1119) {
            int id=int(p.at(139));
            if (id<0 || id>4) throw std::runtime_error("unknown swimming or flying enemy");
            t.kind=Species(unsigned(Species::fish)+id);
        } else if (type==1122) {
            int id=int(p.at(139));
            if (id<0 || id>2) throw std::runtime_error("unknown crossing enemy");
            t.kind=Species(unsigned(Species::carrier)+id);
            t.first_idle=int(p.at(140))/10;
            if (t.kind==Species::carrier && t.first_idle<=0) throw std::runtime_error("invalid bird interval");
        } else t.kind=Species::mine;
        if (!all.configs.count(t.kind)) all.configs.emplace(t.kind,config(t.kind,load));
        t.instance=index;
        t.position=t.origin=detail::placed_anchor(bytes,b,index,"enemy");
        float range=detail::signed_offset(p.at(54));
        t.low=t.position.x+std::min(0.f,range);
        t.high=t.position.x+std::max(0.f,range);
        t.facing=range<1 ? -1 : 1;
        t.state=type==1107 ? 3 : 4;
        if (type==1107) {
            t.idle_time=int(p.at(140));
            t.first_idle=p.at(53)>0 ? int(p.at(53)) : t.idle_time;
            t.timer=t.idle_time-t.first_idle;
        } else {
            t.excursion={range,detail::signed_offset(p.at(55))};
            t.idle_time=int(p.at(type==1124 ? 159 : 141));
            t.timer=int(p.at(53));
            if (t.idle_time<=0) throw std::runtime_error("invalid patrol period");
        }
        t.clip=t.kind==Species::dog ? 0 : 1;
        all.list.push_back(t);
    });
    return all;
}

std::vector<std::string> enemy_sprite_keys(const Enemies& all) {
    std::vector<std::string> keys;
    for (const auto& entry:all.configs) {
        const auto& c=entry.second;
        for (const auto& a:c.idle) if (!a.sprite.empty()) keys.push_back(a.sprite);
        if (!c.run.sprite.empty()) keys.push_back(c.run.sprite);
        if (!c.cargo.empty()) {
            keys.push_back(c.loaded.sprite);
            keys.push_back(c.cargo);
        }
        keys.push_back(c.move.sprite);
    }
    return keys;
}

void step_enemies(Enemies& all, const std::vector<Segment>& lines, const PlatformPlayer& hero) {
    for (auto& t : all.list) {
        if (!t.active) continue;
        const auto& c=all.configs.at(t.kind);
        if (t.kind>Species::leopard) {
            if (t.kind>Species::mine) fly_past(t,c,hero,lines);
            else drift(t,c,hero);
            int span=c.move.frames*1024;
            t.phase=(t.phase+span/c.move.duration_ticks)%span;
            continue;
        }
        if (t.state==16) {
            // 0x44a9f0: collision masks are cleared, so the stunned turtle falls through the floor.
            t.velocity.y+=c.gravity;
            t.position.x+=t.velocity.x;
            t.position.y+=t.velocity.y;
            if (++t.stunned_ticks>300) t.active=false;
            continue;
        }
        float dx=hero.position.x-t.position.x;
        if (t.kind==Species::dog && t.clip==0) {
            bool awake=!hero.sneaking && !hero.swimming && std::abs(dx)<c.run_distance &&
                       std::abs(hero.position.y-t.position.y)<c.body.h;
            if (awake) { t.clip=1; t.facing=dx<0 ? -1 : 1; t.phase=0; }
            else {
                t.velocity.y+=c.gravity;
                move_body(t.position,t.velocity,c.body,lines);
                int span=c.idle[0].frames*1024;
                t.phase=(t.phase+span/c.idle[0].duration_ticks)%span;
                continue;
            }
        }
        t.chasing=c.run_distance>0 && std::abs(dx)<c.run_distance &&
                  std::abs(hero.position.y-t.position.y)<c.body.h && dx*t.facing>0;
        if (t.state==3 && !t.chasing) {
            t.velocity.x*=c.idle_damp;
            t.timer+=10;
            if (t.timer>=t.idle_time) {
                t.facing=t.position.x-t.low>t.high-t.position.x ? -1 : 1;
                if (blocked(t,c,lines)) t.facing=-t.facing;
                t.state=4;
                t.timer=0;
                t.phase=0;
            }
        } else {
            t.state=4;
            float max=t.chasing ? c.run_speed : c.max_velocity;
            float accel=t.chasing ? c.run_accel : c.accel;
            t.velocity.x=std::clamp(t.velocity.x*(t.chasing ? c.run_damp : c.damp)+accel*t.facing,-max,max);
            bool past=t.facing>0 ? t.position.x>=t.high : t.position.x<=t.low;
            if (past || blocked(t,c,lines)) {
                t.facing=-t.facing;
                t.state=3;
                t.chasing=false;
                t.timer=0;
                pick_idle(all,t);
            }
        }
        t.velocity.y+=c.gravity;
        move_body(t.position,t.velocity,c.body,lines);
        const auto& a=current(t,c);
        int span=a.frames*1024;
        t.phase+=span/a.duration_ticks;
        if (t.phase>=span) {
            if (t.state==3) pick_idle(all,t);
            else t.phase%=span;
        }
    }
}

bool knock_down_enemies(Enemies& all,Rect area) {
    bool contact=false;
    for (auto& t:all.list) {
        if (!t.active || t.state==16 || t.kind>Species::leopard) continue;
        auto body=all.configs.at(t.kind).body;
        float left=t.position.x+body.x,top=t.position.y+body.y;
        if (left<area.x+area.w && area.x<left+body.w && top<area.y+area.h && area.y<top+body.h) {
            stun(t);
            contact=true;
        }
    }
    return contact;
}

EnemyContact touch_enemies(Enemies& all, PlatformPlayer& hero, bool boosting) {
    EnemyContact result;
    if (hero.dying || hero.winning || hero.rotator>=0) return result;
    double hx=hero.position.x+hero.body.x, hy=hero.position.y+hero.body.y;
    for (auto& t : all.list) {
        if (!t.active || t.state==16) continue;
        if (t.kind==Species::dog && !t.clip && hero.sneaking) continue;
        const auto& c=all.configs.at(t.kind);
        if (t.fall_ticks && hx<t.drop.x+15 && hx+hero.body.w>t.drop.x-15 &&
            hy<t.drop.y+15 && hy+hero.body.h>t.drop.y-15) {
            t.fall_ticks=0;
            if (hit_player(hero,{0,-5})) result.damage=1;
            return result;
        }
        double tx=t.position.x+c.body.x, ty=t.position.y+c.body.y;
        if (hx>=tx+c.body.w || tx>=hx+hero.body.w || hy>=ty+c.body.h || ty>=hy+hero.body.h) continue;
        double feet=hy+hero.body.h;
        bool swimmer=t.kind==Species::fish || t.kind==Species::shark || t.kind==Species::jumping_fish ||
                     t.kind==Species::passing_fish;
        bool stomp=!swimmer && t.kind!=Species::mine && t.kind!=Species::hedgehog && feet<ty+0.8*c.body.h;
        if (stomp || (swimmer && hero.swimming && boosting)) {
            stun(t);
            if (stomp) bounce_player(hero,c.impulse,c.impulse_ticks);
            result.drops=c.drop_min+((all.rand15()*c.drop_delta)>>15);
            result.angle0=c.drop_angle0;
            result.angle1=c.drop_angle1;
            result.at={t.position.x,float(ty)};
            return result;
        }
        double hero_centre=hx+hero.body.w/2.0, turtle_centre=tx+c.body.w/2.0;
        float kx=hero_centre>turtle_centre ? c.knock_x : -c.knock_x;
        if (hit_player(hero,{kx,c.knock_y})) {
            result.damage=std::max(1,int(std::lround(c.damage)));
            if (t.kind==Species::mine) t.active=false;
        }
        return result;
    }
    return result;
}

void draw_enemies(Image& out, Rect view, const Enemies& all, const CollectibleSpriteLookup& lookup) {
    for (const auto& t : all.list) {
        if (!t.active) continue;
        const auto& c=all.configs.at(t.kind);
        if (t.fall_ticks) {
            const auto& cargo=lookup(c.cargo).get();
            draw_player_frame(out,view,t.drop,cargo,1,0,-cargo.w/2,-cargo.h/2,false);
        }
        const auto& a=current(t,c);
        const Image& strip=lookup(a.sprite);
        if (strip.h%a.frames) throw std::runtime_error("invalid enemy strip: "+a.sprite);
        bool mirror=t.facing>0;
        int ox=mirror ? 2*c.body.x+c.body.w-strip.w-a.offset_x : a.offset_x;
        int frame=std::clamp(t.phase/1024,0,a.frames-1);
        draw_player_frame(out,view,t.position,strip,a.frames,t.state==16 ? 0 : frame,ox,a.offset_y,mirror);
    }
}
}
