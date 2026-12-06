#include "scenery.hpp"

#include <algorithm>
#include <cmath>
#include <stdexcept>

namespace ag {
namespace {
constexpr double pi=3.14159265358979323846;

// Large static runs are cached per scroll group; small ones are cheaper to draw directly each frame.
bool worth_caching(const std::vector<Tile>& tiles) {
    if (tiles.size()>=8) return true;
    for (const auto& t : tiles) if (double(t.width)*t.height>=256.0*256.0) return true;
    return false;
}

Shift sway_offset(const SceneryQuad& q) {
    const auto& s=q.sway;
    Shift d{s.sx,s.sy};
    // 0x433170: sin(pi*t/P) via a 1024-entry table, so one full cycle takes 2P ms.
    if (s.period_x) d.x+=float(std::sin(pi*double(q.time)/s.period_x)*s.amp_x);
    if (s.period_y) d.y+=float(std::sin(pi*double(q.time)/s.period_y)*s.amp_y);
    return d;
}

void step_sway(SceneryQuad& q, const HeroContact& hero) {
    auto& s=q.sway;
    q.time+=10;
    if (s.max_x==0 && s.max_y==0) return;
    const auto& t=q.tile;
    float fx=0, fy=0;
    double left=t.x+t.ox, top=t.y+t.oy;
    if (hero.present && left<hero.box.x+hero.box.w && hero.box.x<left+t.width &&
        top<hero.box.y+hero.box.h && hero.box.y<top+t.height) {
        // Push away from the hero's centre, plus a share of the hero's velocity (0x432e40).
        double tcx=left+t.width/2, tcy=top+t.height/2, hcx=hero.box.x+hero.box.w/2.0, hcy=hero.box.y+hero.box.h/2.0;
        fx=s.couple*hero.vx+(tcx<=hcx ? -s.push : s.push);
        fy=s.couple*hero.vy+(tcy<=hcy ? -s.push : s.push);
    }
    s.vx+=s.rate*(fx-s.spring*s.sx);
    s.vy+=s.rate*(fy-s.spring*s.sy);
    s.sx+=s.vx; s.sy+=s.vy;
    s.vx*=s.damp; s.vy*=s.damp;
    s.sx=std::clamp(s.sx,-s.max_x,s.max_x);
    s.sy=std::clamp(s.sy,-s.max_y,s.max_y);
}

// 0x459310: wrap just beyond the farthest view the clamped camera can reach (800 x 600 screen).
void step_cloud(SceneryQuad& q, float fx, float fy, int map_w, int map_h) {
    auto& t=q.tile;
    t.x+=q.drift_x;
    t.y+=q.drift_y;
    if (!map_w || !map_h) return;
    float rx=float((map_w/2-400)*fx+400), ry=float((map_h/2-300)*fy+300);
    if (q.drift_x>0 && t.x+t.ox>rx) t.x=-rx-t.width;
    else if (q.drift_x<0 && t.x+t.ox+t.width<-rx) t.x=rx-t.ox;
    if (q.drift_y>0 && t.y+t.oy>ry) t.y=-ry-t.height;
    else if (q.drift_y<0 && t.y+t.oy+t.height<-ry) t.y=ry-t.oy;
}

double wave_dy(const Wave& w, int i, int j, std::int64_t time) {
    int phase=w.phase[std::size_t(j)*(w.cols+1)+i];
    return phase<0 ? 0 : std::sin(double(phase+time)*pi/2000)*8;
}

// Draws a (cols x rows) mesh whose vertices only move vertically, over the screen box (x0,y0,w,h).
void draw_wave(Image& out, const SceneryQuad& q, const Image& img, double x0, double y0, double w, double h, double u_shift) {
    const auto& wave=q.wave;
    if (w<=0 || h<=0) return;
    int xa=std::max(0,int(std::floor(x0))), xb=std::min(out.w,int(std::ceil(x0+w)));
    std::vector<double> rows(std::size_t(wave.rows)+1);
    for (int x=xa; x<xb; ++x) {
        double fx=(x+0.5-x0)/w;
        if (fx<0 || fx>=1) continue;
        double cell=fx*wave.cols;
        int i=std::min(wave.cols-1,int(cell));
        double f=cell-i;
        for (int j=0;j<=wave.rows;++j)
            rows[j]=y0+h*j/wave.rows+wave_dy(wave,i,j,q.time)*(1-f)+wave_dy(wave,i+1,j,q.time)*f;
        double tx=fx*img.w+u_shift;
        int sx=int(std::floor(tx))%img.w;
        if (sx<0) sx+=img.w;
        if (q.tile.flip_x) sx=img.w-1-sx;
        for (int j=0;j<wave.rows;++j) {
            double ya=rows[j], yb=rows[j+1];
            if (yb<=ya) continue;
            for (int y=std::max(0,int(std::ceil(ya-0.5))); y<std::min(out.h,int(std::ceil(yb-0.5))); ++y) {
                double v=(j+(y+0.5-ya)/(yb-ya))/wave.rows;
                int sy=std::clamp(int(v*img.h),0,img.h-1);
                if (q.tile.flip_y) sy=img.h-1-sy;
                blend_over(out.pixels[std::size_t(y)*out.w+x],img.pixels[std::size_t(sy)*img.w+sx]);
            }
        }
    }
}

// 0x435a20: a texture window circling with radius A, drawn with blend mode 3 (DESTCOLOR/SRCCOLOR = 2*src*dst).
void draw_caustic(Image& out, const SceneryQuad& q, const Image& img, double x0, double y0, double cam_x, float fx, float fy, double cam_y) {
    const auto& c=q.caustic;
    const auto& t=q.tile;
    double theta=pi*double(q.time)/c.period;
    auto wrap=[](double v, double m){ v=std::fmod(v,m); return v<0 ? v+m : v; };
    double u0=(std::cos(theta)+1)*c.radius+(1-fx)*wrap((t.x+cam_x)*c.scale_u,img.w);
    double v0=(std::sin(theta)+1)*c.radius+(1-fy)*wrap((t.y+cam_y)*c.scale_v,img.h);
    const auto& tint=t.diffuse[0];
    int xa=std::max(0,int(std::ceil(x0-0.5))), xb=std::min(out.w,int(std::ceil(x0+t.width-0.5)));
    int ya=std::max(0,int(std::ceil(y0-0.5))), yb=std::min(out.h,int(std::ceil(y0+t.height-0.5)));
    for (int y=ya; y<yb; ++y) {
        int sy=int(wrap(std::floor(v0+(y+0.5-y0)*c.scale_v),img.h));
        for (int x=xa; x<xb; ++x) {
            auto& d=out.pixels[std::size_t(y)*out.w+x];
            if (!d.a) continue;
            int sx=int(wrap(std::floor(u0+(x+0.5-x0)*c.scale_u),img.w));
            const auto& s=img.pixels[std::size_t(sy)*img.w+sx];
            auto mod=[](std::uint8_t dst, std::uint8_t src, std::uint8_t k) {
                return std::uint8_t(std::min(255u,(2u*dst*(src*k/255u)+127u)/255u));
            };
            d.r=mod(d.r,s.r,tint.r); d.g=mod(d.g,s.g,tint.g); d.b=mod(d.b,s.b,tint.b);
        }
    }
}

void draw_animated(Image& out, Rect camera, const SceneryGroup& g, const SceneryQuad& q, const LoadSprite& load,
                   const SceneryActor& actor) {
    Rect v=layer_view(g.scroll_x,g.scroll_y,camera);
    const auto& t=q.tile;
    double cx=camera.x+camera.w/2.0, cy=camera.y+camera.h/2.0;
    switch (q.type) {
        case 1105: case 1106:
            if (actor) actor(out,v,q);
            else draw_tiles(out,v,{t},load);
            break;
        case 204: {
            // Cull by a generous square: sway and spring add at most a few dozen units.
            double reach=std::hypot(std::max(std::abs(t.ox),std::abs(t.ox+t.width)),std::max(std::abs(t.oy),std::abs(t.oy+t.height)))+64;
            if (t.x+reach<v.x || t.x-reach>v.x+v.w || t.y+reach<v.y || t.y-reach>v.y+v.h) return;
            draw_shaped(out,v,t,load(t.sprite),sway_offset(q),q.sway.edge);
            break;
        }
        case 213: draw_tiles(out,v,{t},load); break;
        case 201: {
            // 0x434ec0: the sea plane spans from y at the layer factor to y at the near factor (MAP 72).
            Rect near=layer_view(g.scroll_x,q.wave.near_factor,camera);
            double top=t.y+t.oy-v.y, bottom=t.y+t.oy-near.y;
            draw_wave(out,q,load(t.sprite),t.x+t.ox-v.x,top,t.width,bottom-top,std::fmod(cx,double(load(t.sprite).w)));
            break;
        }
        case 202: case 203: {
            const auto& img=load(t.sprite);
            draw_wave(out,q,img,t.x+t.ox-v.x,t.y+t.oy-v.y,t.width,t.height,q.wave.scroll ? std::fmod(cx,double(img.w)) : 0);
            break;
        }
        case 1127: draw_caustic(out,q,load(t.sprite),t.x+t.ox-v.x,t.y+t.oy-v.y,cx,g.scroll_x,g.scroll_y,cy); break;
        default: throw std::runtime_error("unsupported animated scenery type");
    }
}
}

Scenery split_scenery(std::vector<SceneryLayer> layers, const std::string& actor_layer, int map_w, int map_h) {
    Scenery result;
    result.map_w=map_w;
    result.map_h=map_h;
    auto* groups=&result.back;
    bool found=false;
    for (auto& layer : layers) {
        if (layer.name==actor_layer) {
            if (found) throw std::runtime_error("duplicate actor layer: "+actor_layer);
            found=true;
            groups=&result.front;
            continue;
        }
        if (layer.quads.empty()) continue;
        if (groups->empty() || groups->back().scroll_x!=layer.scroll_x || groups->back().scroll_y!=layer.scroll_y)
            groups->push_back({layer.scroll_x,layer.scroll_y,{},{}});
        auto& g=groups->back();
        g.layers.push_back(layer.name);
        for (auto& q : layer.quads) {
            bool animated=q.animated();
            if (g.segments.empty() || g.segments.back().animated.empty()!=!animated) g.segments.emplace_back();
            auto& s=g.segments.back();
            if (animated) s.animated.push_back(std::move(q));
            else s.tiles.push_back(std::move(q.tile));
        }
    }
    if (!found) throw std::runtime_error("missing actor layer: "+actor_layer);
    for (auto* side : {&result.back,&result.front})
        for (auto& g : *side) for (auto& s : g.segments) s.cache=worth_caching(s.tiles);
    return result;
}

Rect layer_view(float scroll_x, float scroll_y, Rect camera) {
    if (camera.w<=0 || camera.h<=0) throw std::runtime_error("invalid camera view");
    auto start=[](int origin, int size, float factor) {
        double center=origin+size/2.0;
        return int(std::lround(center*factor-size/2.0));
    };
    return {start(camera.x,camera.w,scroll_x),start(camera.y,camera.h,scroll_y),camera.w,camera.h};
}

void step_scenery(Scenery& scenery, const HeroContact& hero) {
    for (auto* side : {&scenery.back,&scenery.front})
        for (auto& g : *side) for (auto& s : g.segments) for (auto& q : s.animated) {
            switch (q.type) {
                case 204: step_sway(q,hero); break;
                case 213: step_cloud(q,g.scroll_x,g.scroll_y,scenery.map_w,scenery.map_h); break;
                case 1127: q.time=(q.time+10)%(2*std::int64_t(q.caustic.period)); break;
                default: q.time+=10; break;
            }
        }
}

void draw_scenery(Image& target, Rect camera, std::vector<SceneryGroup>& groups, const LoadSprite& load,
                  const std::function<void(const SceneryGroup&)>& after, const SceneryActor& actor) {
    if (target.w!=camera.w || target.h!=camera.h) throw std::runtime_error("scenery viewport mismatch");
    constexpr int margin=64;
    for (auto& g : groups) {
        auto v=layer_view(g.scroll_x,g.scroll_y,camera);
        for (auto& s : g.segments) {
            if (!s.animated.empty()) {
                for (const auto& q : s.animated) draw_animated(target,camera,g,q,load,actor);
                continue;
            }
            if (!s.cache) { draw_tiles(target,v,s.tiles,load); continue; }
            auto& a=s.cached;
            if (!s.image || v.x<a.x || v.y<a.y || std::int64_t(v.x)+v.w>std::int64_t(a.x)+a.w ||
                std::int64_t(v.y)+v.h>std::int64_t(a.y)+a.h) {
                a={v.x-margin,v.y-margin,v.w+2*margin,v.h+2*margin};
                s.image=render(s.tiles,a,load);
            }
            composite(target,*s.image,v.x-a.x,v.y-a.y);
        }
        if (after) after(g);
    }
}
}
