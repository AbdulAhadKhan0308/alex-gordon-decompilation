#include "exit.hpp"
#include "animation_ini.hpp"
#include "map_reader.hpp"

#include <algorithm>
#include <cmath>
#include <optional>
#include <stdexcept>

namespace ag {
namespace {
constexpr double pi=3.14159265358979323846;
constexpr int grid=LevelExit::grid;
enum { ray, firework, rocket };                  // the door's own particle system
enum { rocks, dust, spark, base_dust };          // the level's particle system

int rand15(LevelExit& e) { e.rng=e.rng*214013u+2531011u; return int((e.rng>>16)&0x7fff); }
float unit(LevelExit& e) { return rand15(e)/32768.f; }
Point scatter(LevelExit& e, float radius) {
    double a=unit(e)*2*pi, r=unit(e)*radius;
    return {float(std::cos(a)*r),float(std::sin(a)*r)};
}

// Particle types from Game.exe 0x42ca60 (globals 0x62b9a0-0x62b9c4, 0x62ba34). Base dust has one type per
// world chosen by game +0x141a; level 1's value is not traced, so the port uses the sandy 0x62ba34.
void particle_styles(LevelExit& e) {
    const float tau=float(2*pi), half_pi=float(pi/2), fpi=float(pi);
    e.own.styles={
        {{"fx/ray"},true,false,0,1,0.2f,{{{0,0,100,100,255,255},{0.6f,0,100,100,255,200},{3,0,100,100,255,0}}}},
        {{"fx/firework_spark"},true,false,-0.01f,1,0.3f,{{{0,0,255,200,128,0},{0.3f,0,255,200,128,128},{0,0,255,200,128,0}}}},
        {{"fx/rocket_spark"},true,true,0,1,0.5f,{{{0,0,255,200,128,255},{1,half_pi,255,200,128,255},{1,fpi,255,200,128,0}}}},
    };
    e.level.styles={
        {{"fx/rocks1","fx/rocks2","fx/rocks3","fx/rocks4","fx/rocks5"},false,true,0,1,0.95f,
         {{{0.5f,0,255,255,255,255},{0.5f,5.969f,255,255,255,255},{0,tau,255,255,255,0}}}},
        {{"fx/bomb_dust"},false,true,0.1f,1,0.3f,{{{0.5f,0,200,180,100,0},{0.45f,0.942f,200,180,100,64},{1.5f,fpi,200,180,100,0}}}},
        {{"fx/dark_bomb_spark"},false,true,0.1f,1,0.3f,{{{0.5f,0,200,180,100,0},{0.3f,0,200,180,100,255},{1,0,200,180,100,0}}}},
        {{"fx/bomb_dust"},false,true,0,0.98f,0.2f,{{{0,0,255,230,180,0},{0.5f,0.628f,255,230,180,64},{1,fpi,255,230,180,0}}}},
    };
}

Rect quad_box(const Tile& t) {
    if (t.angle!=0) throw std::runtime_error("rotated level exit quads are not supported");
    return {int(std::lround(t.x+t.ox)),int(std::lround(t.y+t.oy)),int(std::lround(t.width)),int(std::lround(t.height))};
}

Point at(const detail::AnimationIni& ini, const char* section, const char* x="x", const char* y="y") {
    return {float(ini.integer(x,section)),float(ini.integer(y,section))};
}

// Whole-pixel blit; `add` brightens every channel.
void blit(Image& out, const Image& img, double x, double y, int add=0) {
    long left=std::lround(x), top=std::lround(y);
    for (long row=std::max(0L,-top); row<std::min<long>(img.h,out.h-top); ++row)
        for (long col=std::max(0L,-left); col<std::min<long>(img.w,out.w-left); ++col) {
            Pixel p=img.pixels[std::size_t(row)*img.w+col];
            if (!p.a) continue;
            if (add) {
                p.r=std::uint8_t(std::min(255,p.r+add));
                p.g=std::uint8_t(std::min(255,p.g+add));
                p.b=std::uint8_t(std::min(255,p.b+add));
            }
            blend_over(out.pixels[std::size_t(top+row)*out.w+left+col],p);
        }
}

// Nearest-neighbour scaled draw of one strip frame (the flag grows from nothing while it climbs).
void blit_scaled(Image& out, const Image& strip, int frames, int frame, double x, double y, double scale) {
    int fh=strip.h/frames;
    double w=strip.w*scale, h=fh*scale;
    if (w<0.5 || h<0.5) return;
    long x0=std::lround(x), y0=std::lround(y), x1=std::lround(x+w), y1=std::lround(y+h);
    for (long py=std::max(0L,y0); py<std::min<long>(out.h,y1); ++py)
        for (long px=std::max(0L,x0); px<std::min<long>(out.w,x1); ++px) {
            int u=std::clamp(int((px-x0+0.5)/scale),0,strip.w-1), v=std::clamp(int((py-y0+0.5)/scale),0,fh-1);
            blend_over(out.pixels[std::size_t(py)*out.w+px],strip.pixels[std::size_t(frame*fh+v)*strip.w+u]);
        }
}

bool inside(Point p, Point a, Point b, Point c) {
    auto side=[&](Point u, Point v) { return (v.x-u.x)*(p.y-u.y)-(v.y-u.y)*(p.x-u.x); };
    float d1=side(a,b), d2=side(b,c), d3=side(c,a);
    bool neg=d1<-1e-4f || d2<-1e-4f || d3<-1e-4f, pos=d1>1e-4f || d2>1e-4f || d3>1e-4f;
    return !(neg && pos);
}

int cell_alpha(const LevelExit& e, int cell) {
    if (!e.occupied[cell] || !e.released[cell]) return 255;
    return std::max(0,e.cell_life[cell])*255/250;
}

// 0x460b70: one released cell sends a rock up and outward, a dust puff, a spark, and a light ray.
void release(LevelExit& e, int c, int r) {
    Point p{e.door.x+float(e.door.w)*c/grid,e.door.y+float(e.door.h)*r/grid};
    float side=c<grid/2 ? -2.f : 2.f;
    auto jitter=[&](float radius) { auto d=scatter(e,radius); return Point{p.x+d.x,p.y+d.y}; };
    auto drift=[&](float vy) { auto d=scatter(e,0.5f); return Point{side+d.x,vy+d.y}; };
    e.level.spawn(rocks,unsigned(rand15(e)%5),p,drift(-7),700+rand15(e)%500,unit(e)*float(2*pi));
    e.level.spawn(dust,0,jitter(16),drift(0),250+rand15(e)%500,unit(e)*float(2*pi));
    e.level.spawn(spark,0,jitter(16),drift(0),250+rand15(e)%500,unit(e)*float(2*pi));
    e.own.spawn(ray,0,jitter(16),{0,0},250+rand15(e)%250,0);
}

void dissolve(LevelExit& e) {
    if (e.occupied.empty()) {
        // Port fallback when no door art was supplied: every cell is solid.
        Image solid(e.door.w,e.door.h);
        for (auto& px : solid.pixels) px.a=255;
        use_door_art(e,solid);
    }
    for (int k=0; k<5 && e.cells_left>0; ++k) {
        std::vector<int> open;
        for (int c=0; c<grid; ++c) {
            auto& r=e.column_next[c];
            while (r<grid && !e.occupied[r*grid+c]) ++r;
            if (r<grid) open.push_back(c);
        }
        if (open.empty()) { e.cells_left=0; break; }
        int c=open[std::size_t(rand15(e))%open.size()], r=e.column_next[c]++;
        e.released[r*grid+c]=1;
        --e.cells_left;
        release(e,c,r);
    }
    // 0x470770: released cells fade over 250 ms; +0x260 counts those still fading, including the one
    // that just reached zero, so the gate state begins one tick after the last fade ends.
    int fading=0;
    for (int i=0; i<grid*grid; ++i)
        if (e.released[i] && e.cell_life[i]>0) { e.cell_life[i]-=10; ++fading; }
    if (e.cells_left==0 && fading==0) { e.state=3; e.sheen_wait=rand15(e)%4000+500; }
}

void emit_ambient(LevelExit& e) {
    // Door contact (0x46fce0): firework and rocket sparkles, 50 per second each, for good, over the crystal.
    if (e.state>=1 && ++e.sparkle_credit>=2) {
        e.sparkle_credit=0;
        for (unsigned style : {unsigned(firework),unsigned(rocket)}) {
            Point p{e.door.x+152+unit(e)*348,e.door.y+45+unit(e)*439};
            e.own.spawn(style,0,p,{0,0},500+rand15(e)%250,unit(e)*float(2*pi));
        }
    }
    // State 1 -> 2 (0x4610e9): two base-dust emitters, 100 per second each, from 0.5 s to 2.5 s.
    if (e.state>=2 && e.dust_ticks<250) {
        if (e.dust_ticks++>=50)
            for (int side=0; side<2; ++side) {
                Point p{e.door.x+e.door.w*(0.25f+0.25f*side+0.25f*unit(e)),float(e.door.y+e.door.h)};
                Point v{side ? 2*unit(e) : -2*unit(e),-unit(e)};
                e.level.spawn(base_dust,0,p,v,1000+rand15(e)%500,unit(e)*float(2*pi));
            }
    }
}
}

LevelExit read_exit(const Bytes& bytes, const Map& map, const Bytes& ini_bytes) {
    LevelExit e;
    std::optional<Tile> door, pole;
    for (unsigned i=0; i<map.instances.size(); ++i) {
        unsigned type=map.definitions.at(map.instances[i].tag).tag;
        if (type==1105 && !door) door=detail::read_quad(bytes,map,i);
        if (type==1106 && !pole) pole=detail::read_quad(bytes,map,i);
    }
    if (!door) return e;
    detail::AnimationIni ini(ini_bytes,"entrance",{"eye_plate","eye","crystal","gate","flag"});
    e.present=true;
    e.door=quad_box(*door);
    e.door_sprite=door->sprite;
    e.plate=sprite_key(ini.value("image","eye_plate"));
    e.eye=sprite_key(ini.value("image","eye"));
    e.crystal=sprite_key(ini.value("image","crystal"));
    e.gate=sprite_key(ini.value("image","gate"));
    e.blink=sprite_key(ini.value("blink","gate"));
    e.plate_at=at(ini,"eye_plate");
    e.eye0=at(ini,"eye","x0","y0");
    e.eye1=at(ini,"eye","x1","y1");
    e.crystal_at=at(ini,"crystal");
    e.gate_at=at(ini,"gate");
    e.radius=float(ini.integer("radius","eye",0,1000));
    if (pole) {
        e.has_flag=true;
        e.pole=quad_box(*pole);
        // 0x4012d0: `time` is the whole loop (700 ms -> 70 ticks), not a per-frame delay.
        e.flag={sprite_key(ini.value("name","flag")),ini.integer("frames","flag",1,256),ini.integer("sprx","flag"),
                ini.integer("spry","flag"),ini.integer("time","flag",10,32767)/10};
    }
    particle_styles(e);
    return e;
}

void use_door_art(LevelExit& e, const Image& art) {
    if (!e.present) return;
    if (art.w<grid || art.h<grid || art.w>65535 || art.h>65535) throw std::runtime_error("invalid door art");
    e.art_w=art.w;
    e.art_h=art.h;
    double cw=double(art.w)/grid, ch=double(art.h)/grid;
    // 0x460b00: a cell is solid when its average alpha is at least 1.
    e.occupied.assign(grid*grid,0);
    e.cells_total=0;
    for (int r=0; r<grid; ++r) for (int c=0; c<grid; ++c) {
        int x0=int(c*cw), x1=int((c+1)*cw), y0=int(r*ch), y1=int((r+1)*ch);
        long sum=0, count=0;
        for (int y=y0; y<y1; ++y) for (int x=x0; x<x1; ++x) { sum+=art.pixels[std::size_t(y)*art.w+x].a; ++count; }
        if (count && sum>=count) { e.occupied[r*grid+c]=1; ++e.cells_total; }
    }
    // 0x470410: 33 x 33 vertices, each moved up to 0.3 cell at random and kept on the image.
    std::vector<Point> v(std::size_t(grid+1)*(grid+1));
    for (int j=0; j<=grid; ++j) for (int i=0; i<=grid; ++i) {
        float x=float(i*cw+(unit(e)*2-1)*0.3*cw), y=float(j*ch+(unit(e)*2-1)*0.3*ch);
        v[std::size_t(j)*(grid+1)+i]={std::clamp(x,0.f,float(art.w)),std::clamp(y,0.f,float(art.h))};
    }
    auto vert=[&](int i, int j) { return v[std::size_t(j)*(grid+1)+i]; };
    auto contains=[&](Point p, int c, int r) {
        if (c<0 || r<0 || c>=grid || r>=grid) return false;
        Point a=vert(c,r), b=vert(c+1,r), cc=vert(c+1,r+1), d=vert(c,r+1);
        return inside(p,a,b,cc) || inside(p,a,cc,d);
    };
    e.owner.assign(std::size_t(art.w)*art.h,0);
    for (int y=0; y<art.h; ++y) for (int x=0; x<art.w; ++x) {
        Point p{x+0.5f,y+0.5f};
        int c0=std::min(grid-1,int(p.x/cw)), r0=std::min(grid-1,int(p.y/ch)), found=-1;
        if (contains(p,c0,r0)) found=r0*grid+c0;
        for (int dr=-1; dr<=1 && found<0; ++dr)
            for (int dc=-1; dc<=1 && found<0; ++dc)
                if ((dr || dc) && contains(p,c0+dc,r0+dr)) found=(r0+dr)*grid+c0+dc;
        e.owner[std::size_t(y)*art.w+x]=std::uint16_t(found<0 ? r0*grid+c0 : found);
    }
    e.released.assign(grid*grid,0);
    e.cell_life.assign(grid*grid,250);
    e.column_next.assign(grid,0);
    e.cells_left=e.cells_total;
}

std::vector<std::string> exit_sprite_keys(const LevelExit& e) {
    if (!e.present) return {};
    std::vector<std::string> keys{e.door_sprite,e.plate,e.eye,e.crystal,e.gate,e.blink};
    if (e.has_flag) keys.push_back(e.flag.sprite);
    for (const auto* system : {&e.own,&e.level})
        for (const auto& s : system->styles) keys.insert(keys.end(),s.sprites.begin(),s.sprites.end());
    std::sort(keys.begin(),keys.end());
    keys.erase(std::unique(keys.begin(),keys.end()),keys.end());
    return keys;
}

void step_exit(LevelExit& e, PlatformPlayer& hero) {
    if (!e.present) return;
    e.own.step();
    e.level.step();
    if (e.flag_shown) {
        e.flag_ms+=10;
        int span=e.flag.frames<<10;
        e.flag_phase=(e.flag_phase+span/e.flag.duration_ticks)%span;
    }
    switch (e.state) {
        case 0: {
            // 0x4613f0: both pupils lean up to `radius` toward the top centre of Alex's box.
            float mx=e.door.x+(e.eye0.x+e.eye1.x)/2, my=e.door.y+(e.eye0.y+e.eye1.y)/2;
            float dx=hero.position.x+hero.body.x+hero.body.w*0.5f-mx, dy=hero.position.y+hero.body.y-my;
            float len=std::hypot(dx,dy);
            if (len>e.radius && len>0) { dx*=e.radius/len; dy*=e.radius/len; }
            e.look={dx,dy};
            if (hero.dying) break;
            // Contact (0x46fce0) needs the hero overlapping the door. Port choice fitted to footage 5:10:
            // the flag starts when Alex's box reaches the door's centre line, not the rock's edge.
            double hx=hero.position.x+hero.body.x, hy=hero.position.y+hero.body.y, centre=e.door.x+e.door.w/2.0;
            if (hx<=centre && hx+hero.body.w>=centre && hy<e.door.y+e.door.h && hy+hero.body.h>e.door.y) {
                hero.winning=true;
                e.hero_stage=1;
                if (e.has_flag) { e.state=1; e.flag_shown=true; e.flag_ms=0; }
                else e.state=2;
            }
            break;
        }
        case 1:
            if (e.flag_ms>=1000) e.state=2;
            break;
        case 2:
            dissolve(e);
            break;
        default:
            e.gate_ms+=10;
            if (e.sheen_ms>0) {
                e.sheen_ms+=10;
                if (e.sheen_ms>=2000) { e.sheen_ms=0; e.sheen_wait=rand15(e)%4000+500; }
            } else if ((e.sheen_wait-=10)<=0) e.sheen_ms=10;
            break;
    }
    emit_ambient(e);
    // 0x4126b0 win states: wait on the ground for the gate, play [win] once, then 150 ticks to the banner.
    switch (e.hero_stage) {
        case 1: if (e.state==3 && (hero.grounded || hero.swimming)) { e.hero_stage=2; hero.cheering=true; } break;
        case 2: if (hero.finished) { e.hero_stage=3; e.outro=0; } break;
        case 3: if (e.outro<150 && ++e.outro==150) e.complete=true; break;
        default: break;
    }
}

int hero_opacity(const LevelExit& e) {
    // Footage 5:14-5:15 shows Alex fading out before the banner.
    if (e.hero_stage!=3) return 255;
    return 255*(150-e.outro)/150;
}

void draw_exit(Image& out, Rect v, const SceneryQuad& q, const LevelExit& e, const LoadSprite& load) {
    if (q.type==1106) {
        if (e.flag_shown) {
            const Image& strip=load(e.flag.sprite);
            if (strip.h%e.flag.frames) throw std::runtime_error("invalid flag strip");
            // 0x45eb60: the cloth grows over 0.5 s and climbs the pole over 1 s; it is drawn before the pole.
            double t=std::min(e.flag_ms,1000), scale=std::min(t/500,1.0), fh=strip.h/e.flag.frames;
            double x=e.pole.x+e.pole.w*0.5+e.flag.offset_x*scale;
            double y=e.pole.y+e.flag.offset_y*scale+(1000-t)*(e.pole.h-fh*scale)/1000;
            blit_scaled(out,strip,e.flag.frames,e.flag_phase>>10,x-v.x,y-v.y,scale);
        }
        draw_tiles(out,v,{q.tile},load);
        return;
    }
    double ox=e.door.x-v.x, oy=e.door.y-v.y;
    if (e.state<2) {
        draw_tiles(out,v,{q.tile},load);
        const Image& eye=load(e.eye);
        for (auto p : {e.eye0,e.eye1})
            blit(out,eye,ox+p.x+e.look.x-eye.w/2,oy+p.y+e.look.y-eye.h/2);
        blit(out,load(e.plate),ox+e.plate_at.x,oy+e.plate_at.y);
        e.level.draw(out,v,load);
        return;
    }
    // 0x4614b0: crystal, gate, the door's own particles, then (while dissolving) the door mesh on top.
    int pulse=e.state==3 ? int(32*(0.5+0.5*std::sin(e.gate_ms*pi/1000))) : 0;
    blit(out,load(e.crystal),ox+e.crystal_at.x,oy+e.crystal_at.y,pulse);
    const Image& gate=load(e.gate);
    blit(out,gate,ox+e.gate_at.x,oy+e.gate_at.y);
    if (e.state==3 && e.sheen_ms>0) {
        // blink.tga sweeps down the gate over 2 s (texture offset 1 - t/2000), added where the gate is opaque.
        const Image& sheen=load(e.blink);
        double shift=1-e.sheen_ms/2000.0;
        long left=std::lround(ox+e.gate_at.x), top=std::lround(oy+e.gate_at.y);
        for (int gy=0; gy<gate.h; ++gy) {
            double tv=double(gy)/gate.h+shift;
            if (tv>=1 || top+gy<0 || top+gy>=out.h) continue;
            int row=std::min(sheen.h-1,int(tv*sheen.h));
            for (int gx=0; gx<gate.w; ++gx) {
                if (left+gx<0 || left+gx>=out.w) continue;
                auto a=gate.pixels[std::size_t(gy)*gate.w+gx].a;
                if (!a) continue;
                int s=sheen.pixels[std::size_t(row)*sheen.w+std::min(sheen.w-1,gx*sheen.w/gate.w)].r*a/255;
                if (!s) continue;
                auto& d=out.pixels[std::size_t(top+gy)*out.w+left+gx];
                d.r=std::uint8_t(std::min(255,d.r+s)); d.g=std::uint8_t(std::min(255,d.g+s)); d.b=std::uint8_t(std::min(255,d.b+s));
            }
        }
    }
    e.own.draw(out,v,load);
    if (e.state==2) {
        const Image& art=load(q.tile.sprite);
        long left=std::lround(ox), top=std::lround(oy);
        for (long y=std::max(0L,top); y<std::min<long>(out.h,top+e.door.h); ++y)
            for (long x=std::max(0L,left); x<std::min<long>(out.w,left+e.door.w); ++x) {
                int u=int((x-left)*art.w/e.door.w), t=int((y-top)*art.h/e.door.h);
                Pixel p=art.pixels[std::size_t(t)*art.w+u];
                if (!p.a) continue;
                int cell;
                if (art.w==e.art_w && art.h==e.art_h) cell=e.owner[std::size_t(t)*art.w+u];
                else cell=std::min(grid-1,t*grid/art.h)*grid+std::min(grid-1,u*grid/art.w);
                int alpha=cell_alpha(e,cell);
                if (!alpha) continue;
                p.a=std::uint8_t(p.a*alpha/255);
                blend_over(out.pixels[std::size_t(y)*out.w+x],p);
            }
    }
    e.level.draw(out,v,load);
}
}
