#include "scenery.hpp"

#include <algorithm>
#include <cmath>
#include <cstring>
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

// A cache covers the view plus this margin, and follows the camera once it drifts `recenter` pixels.
constexpr int cache_margin=64, recenter=24;

// First and one-past-last opaque-enough column of a row (both 0 when the row is empty).
std::pair<int,int> row_span(const Pixel* row, int from, int to) {
    int a=from;
    while (a<to && !row[a].a) ++a;
    if (a==to) return {0,0};
    int b=to;
    while (!row[b-1].a) --b;
    return {a,b};
}
std::pair<int,int> join(std::pair<int,int> p, std::pair<int,int> q) {
    if (p.first==p.second) return q;
    if (q.first==q.second) return p;
    return {std::min(p.first,q.first),std::max(p.second,q.second)};
}

// Moves the cached picture so that pixel (x,y) shows what was at (x+dx, y+dy); vacated pixels are stale.
void shift_image(Image& img, int dx, int dy) {
    const int w=img.w, h=img.h, cols=w-std::abs(dx), to=dx<0 ? -dx : 0, from=dx>0 ? dx : 0;
    auto move=[&](int y) {
        std::memmove(img.pixels.data()+std::size_t(y)*w+to,img.pixels.data()+std::size_t(y+dy)*w+from,
                     std::size_t(cols)*sizeof(Pixel));
    };
    if (dy>=0) for (int y=0; y<h-dy; ++y) move(y);
    else for (int y=h-1; y>=-dy; --y) move(y);
}

// Re-targets a cached segment to `want`. When the old picture overlaps, it is shifted and only the newly
// exposed strips are drawn: pixels depend only on their world position, so strips match a full render, and
// the camera no longer stalls on a whole-layer redraw every 64 px.
void refresh(ScenerySegment& s, Rect want, const std::vector<Tile>& tiles, const LoadSprite& load) {
    const Rect old=s.cached;
    const int dx=want.x-old.x, dy=want.y-old.y;
    if (!s.image || old.w!=want.w || old.h!=want.h || std::abs(dx)>=want.w || std::abs(dy)>=want.h) {
        s.image=render(tiles,want,load);
        s.cached=want;
        s.spans.resize(std::size_t(want.h));
        for (int y=0; y<want.h; ++y) s.spans[y]=row_span(s.image->pixels.data()+std::size_t(y)*want.w,0,want.w);
        return;
    }
    Image& img=*s.image;
    shift_image(img,dx,dy);
    std::vector<std::pair<int,int>> spans(std::size_t(want.h),{0,0});
    // Rows that were kept keep their span, moved and clipped to the kept columns (a span may over-cover).
    const int keep0=dx<0 ? -dx : 0, keep1=dx>0 ? want.w-dx : want.w;
    for (int y=0; y<want.h; ++y) {
        int src=y+dy;
        if (src<0 || src>=want.h) continue;
        auto [a,b]=s.spans[src];
        a=std::max(a-dx,keep0);
        b=std::min(b-dx,keep1);
        if (a<b) spans[y]={a,b};
    }
    auto paint=[&](Rect band) {
        if (band.w<=0 || band.h<=0) return;
        Image part=render(tiles,band,load);
        const int x0=band.x-want.x, y0=band.y-want.y;
        for (int y=0; y<band.h; ++y) {
            const Pixel* src=part.pixels.data()+std::size_t(y)*band.w;
            std::copy_n(src,band.w,img.pixels.data()+std::size_t(y0+y)*want.w+x0);
            auto found=row_span(src,0,band.w);
            if (found.first!=found.second) found={found.first+x0,found.second+x0};
            spans[y0+y]=join(spans[y0+y],found);
        }
    };
    if (dx>0) paint({want.x+want.w-dx,want.y,dx,want.h});
    else if (dx<0) paint({want.x,want.y,-dx,want.h});
    // Rows entering at the top or bottom: only the columns the strip above has not drawn.
    const int c0=dx<0 ? -dx : 0, c1=dx>0 ? want.w-dx : want.w;
    if (dy>0) paint({want.x+c0,want.y+want.h-dy,c1-c0,dy});
    else if (dy<0) paint({want.x+c0,want.y,c1-c0,-dy});
    s.cached=want;
    s.spans=std::move(spans);
}

// Composites the view-sized window at (sx,sy) of a cached segment, visiting only each row's drawn span.
void composite_spans(Image& target, const ScenerySegment& s, int sx, int sy) {
    const Image& src=*s.image;
    if (sx<0 || sy<0 || sx+target.w>src.w || sy+target.h>src.h) throw std::runtime_error("cached layer misses the view");
    for (int y=0; y<target.h; y+=target.step()) {
        auto [a,b]=s.spans[std::size_t(sy+y)];
        int x0=std::max(a-sx,0), x1=std::min(b-sx,target.w);
        const Pixel* from=src.pixels.data()+std::size_t(sy+y)*src.w+sx;
        Pixel* to=target.pixels.data()+std::size_t(y)*target.w;
        for (int x=target.first_sample(x0); x<x1; x+=target.step()) blend_over(to[x],from[x]);
    }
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
    if (xb<=xa) return;
    // Each vertex's offset once per frame rather than once per screen column.
    const int stride=wave.cols+1;
    std::vector<double> dy(std::size_t(stride)*(wave.rows+1));
    for (int j=0;j<=wave.rows;++j) for (int i=0;i<=wave.cols;++i) dy[std::size_t(j)*stride+i]=wave_dy(wave,i,j,q.time);
    std::vector<double> rows(std::size_t(wave.rows)+1);
    for (int x=out.first_sample(xa); x<xb; x+=out.step()) {
        double fx=(x+0.5-x0)/w;
        if (fx<0 || fx>=1) continue;
        double cell=fx*wave.cols;
        int i=std::min(wave.cols-1,int(cell));
        double f=cell-i;
        for (int j=0;j<=wave.rows;++j)
            rows[j]=y0+h*j/wave.rows+dy[std::size_t(j)*stride+i]*(1-f)+dy[std::size_t(j)*stride+i+1]*f;
        double tx=fx*img.w+u_shift;
        int sx=int(std::floor(tx))%img.w;
        if (sx<0) sx+=img.w;
        if (q.tile.flip_x) sx=img.w-1-sx;
        for (int j=0;j<wave.rows;++j) {
            double ya=rows[j], yb=rows[j+1];
            if (yb<=ya) continue;
            double inv=1/(yb-ya);
            int first=out.first_sample(std::max(0,int(std::ceil(ya-0.5))));
            for (int y=first; y<std::min(out.h,int(std::ceil(yb-0.5))); y+=out.step()) {
                double v=(j+(y+0.5-ya)*inv)/wave.rows;
                int sy=std::clamp(int(v*img.h),0,img.h-1);
                if (q.tile.flip_y) sy=img.h-1-sy;
                blend_over(out.pixels[std::size_t(y)*out.w+x],img.pixels[std::size_t(sy)*img.w+sx]);
            }
        }
    }
}

// min(255, (2*dst*m + 127)/255) for every dst and modulator m: the caustic blend without divisions.
const std::uint8_t* modulate_table() {
    static const std::vector<std::uint8_t> table=[] {
        std::vector<std::uint8_t> t(256*256);
        for (unsigned d=0; d<256; ++d) for (unsigned m=0; m<256; ++m)
            t[d*256+m]=std::uint8_t(std::min(255u,(2u*d*m+127u)/255u));
        return t;
    }();
    return table.data();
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
    double width=fx==0 && t.width==800 ? std::max(out.w,800) : t.width;
    int xa=std::max(0,int(std::ceil(x0-0.5))), xb=std::min(out.w,int(std::ceil(x0+width-0.5)));
    int ya=std::max(0,int(std::ceil(y0-0.5))), yb=std::min(out.h,int(std::ceil(y0+t.height-0.5)));
    if (xb<=xa || yb<=ya) return;
    std::vector<int> sxs(std::size_t(xb-xa));
    for (int x=xa; x<xb; ++x) sxs[x-xa]=int(wrap(std::floor(u0+(x+0.5-x0)*c.scale_u),img.w));
    // The texel times the tint, src*k/255, per channel.
    std::uint8_t mr[256], mg[256], mb[256];
    for (unsigned s=0; s<256; ++s) {
        mr[s]=std::uint8_t(s*tint.r/255u);
        mg[s]=std::uint8_t(s*tint.g/255u);
        mb[s]=std::uint8_t(s*tint.b/255u);
    }
    const std::uint8_t* mod=modulate_table();
    for (int y=out.first_sample(ya); y<yb; y+=out.step()) {
        int sy=int(wrap(std::floor(v0+(y+0.5-y0)*c.scale_v),img.h));
        const Pixel* texels=img.pixels.data()+std::size_t(sy)*img.w;
        Pixel* row=out.pixels.data()+std::size_t(y)*out.w;
        for (int x=out.first_sample(xa); x<xb; x+=out.step()) {
            auto& d=row[x];
            if (!d.a) continue;
            const auto& s=texels[sxs[x-xa]];
            d.r=mod[d.r*256u+mr[s.r]];
            d.g=mod[d.g*256u+mg[s.g]];
            d.b=mod[d.b*256u+mb[s.b]];
        }
    }
}

void draw_stream(Image& out, Rect view, const SceneryQuad& q, const LoadSprite& load) {
    const auto& t=q.tile;
    const auto& s=q.stream;
    float left=t.x+t.ox,top=t.y+t.oy;
    if (left>=view.x+view.w || top>=view.y+view.h || left+t.width<=view.x || top+t.height<=view.y) return;
    const auto& pattern=load(s.texture);
    thread_local Image sheet(1,1);
    thread_local std::vector<int> columns;
    sheet=load(t.sprite);
    columns.resize(sheet.w);
    for (int x=0;x<sheet.w;++x) columns[x]=int(std::fmod(x*double(s.scale_u),pattern.w));
    // Drift the second texture down inside the stationary waterfall's mask.
    double offset=double(q.time%s.period)*pattern.h/s.period;
    auto mix=[&](int a,int b) { return std::uint8_t((a*(255-s.strength)+b*s.strength)/255); };
    for (int y=0;y<sheet.h;++y) {
        double v=y*double(s.scale_v)-offset;
        int row=int(std::floor(std::fmod(v,pattern.h)));
        if (row<0) row+=pattern.h;
        for (int x=0;x<sheet.w;++x) {
            auto& texel=sheet.pixels[std::size_t(y)*sheet.w+x];
            if (!texel.a) continue;
            auto other=pattern.pixels[std::size_t(row)*pattern.w+columns[x]];
            texel={mix(texel.r,other.r),mix(texel.g,other.g),mix(texel.b,other.b),texel.a};
        }
    }
    draw_tiles(out,view,{t},[&](const std::string&) -> const Image& { return sheet; });
}

void draw_animated(Image& out, Rect camera, const SceneryGroup& g, const SceneryQuad& q, const LoadSprite& load,
                   const SceneryActor& actor) {
    Rect v=layer_view(g.scroll_x,g.scroll_y,camera);
    const auto& t=q.tile;
    double cx=camera.x+camera.w/2.0, cy=camera.y+camera.h/2.0;
    bool screen_strip=g.scroll_x==0 && t.width==800 && camera.w>800;
    double left=screen_strip ? 0 : t.x+t.ox-v.x, width=screen_strip ? camera.w : t.width;
    switch (q.type) {
        case 1105: case 1106: case 1110:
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
        case 200: case 213: draw_tiles(out,v,{t},load); break;
        case 205: draw_stream(out,v,q,load); break;
        case 210: {
            float reach=t.width+t.height+std::abs(t.ox)+std::abs(t.oy);
            if (t.x+reach<v.x || t.x-reach>v.x+v.w || t.y+reach<v.y || t.y-reach>v.y+v.h) return;
            Tile glow=t;
            double phase=2*pi*(q.time%q.glow_period)/q.glow_period;
            double alpha=(q.glow_min+(255-q.glow_min)*(.5+.5*std::cos(phase)))/255;
            for (auto& pixel:glow.diffuse) pixel.a=std::uint8_t(std::lround(pixel.a*alpha));
            draw_tiles(out,v,{glow},load);
            break;
        }
        case 201: {
            // 0x434ec0: the sea plane spans from y at the layer factor to y at the near factor (MAP 72).
            Rect near=layer_view(g.scroll_x,q.wave.near_factor,camera);
            double top=t.y+t.oy-v.y, bottom=t.y+t.oy-near.y;
            draw_wave(out,q,load(t.sprite),left,top,width,bottom-top,std::fmod(cx,double(load(t.sprite).w)));
            break;
        }
        case 202: case 203: {
            const auto& img=load(t.sprite);
            draw_wave(out,q,img,left,t.y+t.oy-v.y,width,t.height,q.wave.scroll ? std::fmod(cx,double(img.w)) : 0);
            break;
        }
        case 1127: draw_caustic(out,q,load(t.sprite),left,t.y+t.oy-v.y,cx,g.scroll_x,g.scroll_y,cy); break;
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
        if (groups==&result.back && groups->size()==1 && g.layers.size()==1 &&
            (layer.name=="sky" || layer.name=="back") && !g.segments.front().tiles.empty())
            g.backdrop=bounds(g.segments.front().tiles);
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
    for (auto& g : groups) {
        auto v=layer_view(g.scroll_x,g.scroll_y,camera);
        if (g.backdrop && (camera.w>800 || camera.h>600)) {
            // A wide camera can look beyond the ends of the painted sky, not the playable map.
            const auto& b=*g.backdrop;
            if (b.w>=v.w) v.x=std::clamp(v.x,b.x,b.x+b.w-v.w);
            if (b.h>=v.h) v.y=std::clamp(v.y,b.y,b.y+b.h-v.h);
        }
        for (auto& s : g.segments) {
            if (!s.animated.empty()) {
                for (const auto& q : s.animated) draw_animated(target,camera,g,q,load,actor);
                continue;
            }
            const auto& a=s.cached;
            if (!s.cache || !s.image || a.w!=v.w+2*cache_margin || a.h!=v.h+2*cache_margin ||
                std::abs(v.x-cache_margin-a.x)>recenter || std::abs(v.y-cache_margin-a.y)>recenter) {
                // The fixed tint is still static at a given width. Widen it on a cache miss, not every frame.
                std::vector<Tile> wide;
                if (g.scroll_x==0 && v.w>800) {
                    wide=s.tiles;
                    for (auto& tile:wide) if (tile.width==800) { tile.ox=v.x-tile.x; tile.width=float(v.w); }
                }
                const auto& tiles=wide.empty() ? s.tiles : wide;
                if (!s.cache) { draw_tiles(target,v,tiles,load); continue; }
                refresh(s,{v.x-cache_margin,v.y-cache_margin,v.w+2*cache_margin,v.h+2*cache_margin},tiles,load);
            }
            composite_spans(target,s,v.x-s.cached.x,v.y-s.cached.y);
        }
        if (after) after(g);
    }
}
}
