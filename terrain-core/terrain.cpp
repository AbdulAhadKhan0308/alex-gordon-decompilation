#include "terrain.hpp"
#include "player.hpp"
#include "map_reader.hpp"
#include "scenery.hpp"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <limits>
#include <map>
#include <optional>
#include <stdexcept>

namespace ag {
namespace {
using detail::Reader;
using detail::property;

struct Definition {
    std::string key, secondary;
    bool flip_x{}, flip_y{}, repeat{}, light{};
    std::array<unsigned,4> alpha{255,255,255,255};
};

// Sprite-backed classes drawn as quads: 200 static, 201 water, 202 reflection, 203 waterline,
// 204 swaying decor, 205 streams, 210 lights, 213 cloud and 1127 water caustics. Doors, flags and moving presses keep
// their layer slots so the surrounding terrain can mask the moving parts.
bool is_scenery_type(unsigned type) {
    return (type>=200 && type<=205) || type==210 || type==213 || type==1127 ||
           type==1105 || type==1106 || type==1110;
}

// MSVC rand(): the game seeds it elsewhere, so phases will not match a particular Windows run.
struct OriginalRand {
    std::uint32_t state=1;
    int next() { state=state*214013u+2531011u; return int((state>>16)&0x7fff); }
};

void animate(SceneryQuad& q, const std::map<unsigned,double>& p, OriginalRand& rng) {
    auto get=[&](unsigned id, double fallback=0) { auto it=p.find(id); return it==p.end() ? fallback : it->second; };
    auto waves=[&](int cols, int rows, bool all, bool middle_only) {
        q.wave.cols=cols; q.wave.rows=rows;
        q.wave.phase.assign(std::size_t(cols+1)*(rows+1),-1);
        for (int j=0;j<=rows;++j) for (int i=0;i<=cols;++i) {
            bool inner=i>0 && i<cols && j>0 && j<rows;
            if (all || (middle_only ? (j==1 && i>0 && i<cols) : inner)) q.wave.phase[std::size_t(j)*(cols+1)+i]=rng.next()%2000;
        }
    };
    switch (q.type) {
        case 204: {
            auto& s=q.sway;
            s.edge=int(get(79)); s.period_x=int(get(80)); s.period_y=int(get(81));
            s.amp_x=float(get(82)); s.amp_y=float(get(83)); s.max_x=float(get(84)); s.max_y=float(get(85));
            s.couple=float(get(86)); s.push=float(get(87)); s.spring=float(get(88)); s.rate=float(get(89)); s.damp=float(get(90));
            if (s.edge<0 || s.edge>3 || s.period_x<0 || s.period_y<0) throw std::runtime_error("invalid sway settings");
            q.time=(std::int64_t(rng.next())*(s.period_x+s.period_y))>>15;   // 0x432df0
            break;
        }
        case 205: {
            auto& s=q.stream;
            s.scale_u=float(get(93)); s.scale_v=float(get(94));
            s.period=int(get(95)); s.strength=int(get(96));
            if (s.texture.empty() || s.period<=0 || get(92)!=270 || q.tile.angle!=0 ||
                s.scale_u<=0 || s.scale_v<=0 || s.strength<0 || s.strength>255)
                throw std::runtime_error("invalid or unsupported waterfall settings");
            break;
        }
        case 210:
            q.glow_period=int(get(155));
            q.glow_min=int(get(156));
            q.time=int(get(53));
            if (q.glow_period<=0 || q.glow_min<0 || q.glow_min>255 || q.time<0)
                throw std::runtime_error("invalid glow settings");
            break;
        case 213: q.drift_x=float(get(124)/100); q.drift_y=float(get(125)/100); break;  // 0x45ae20
        case 201: q.wave.near_factor=float(get(72,1)); q.wave.scroll=true; waves(5,5,false,false); break;
        case 202: waves(5,2,false,true); break;
        case 203: q.wave.scroll=true; waves(5,2,true,false); break;
        case 1127:
            q.caustic={int(get(95)),int(get(54)),float(get(93)),float(get(94))};
            if (q.caustic.period<=0) throw std::runtime_error("invalid caustic period");
            q.time=std::int64_t(get(53))%(2*std::int64_t(q.caustic.period));
            break;
        default: break;
    }
}

}

// Accept only a literal asset key, never interpret a map or INI string as a host path.
std::string sprite_key(std::string s) {
    for (auto& ch : s) {
        if (ch >= 'A' && ch <= 'Z') ch += 'a' - 'A';
        if (ch == '\\') ch = '/';
    }
    if (s.size() <= 9 || s.compare(0,5,"data/") != 0 || (s.substr(s.size()-4) != ".tga" && s.substr(s.size()-4) != ".jpg"))
        throw std::runtime_error("invalid sprite key: " + s);
    auto key = s.substr(5,s.size()-9);
    if (key.front()=='/' || key.back()=='/' || key.find("//")!=std::string::npos ||
        key.find_first_not_of("abcdefghijklmnopqrstuvwxyz0123456789_-/") != std::string::npos)
        throw std::runtime_error("invalid sprite path components: " + s);
    return key;
}

namespace {
Definition read_definition(const Bytes& bytes, Block b) {
    Reader r(bytes,b.payload,b.end);
    Definition d;
    while (!r.done()) {
        auto p = property(r);
        if (p.id == 12) { p.expect(9); d.key = sprite_key(p.text); }
        if (p.id == 13 && b.tag==205) { p.expect(9); d.secondary=sprite_key(p.text); }
        if (p.id == 5) { p.expect(6); d.light=p.integer!=0; }
        if (p.id == 8 || p.id == 9 || p.id == 71) {
            p.expect(6);
            (p.id == 8 ? d.flip_x : p.id == 9 ? d.flip_y : d.repeat) = p.integer != 0;
        }
        if (p.id >= 18 && p.id <= 21) { p.expect(6); d.alpha[p.id-18] = p.integer; }
    }
    if (d.key.empty()) throw std::runtime_error("missing terrain sprite key");
    return d;
}

Tile read_tile(const Bytes& bytes, Block b, const Definition& d, unsigned index) {
    Reader r(bytes,b.payload,b.end);
    Tile t;
    t.instance = index; t.sprite = d.key; t.flip_x = d.flip_x; t.flip_y = d.flip_y; t.repeat = d.repeat;
    t.light=d.light;
    r.skip(2);
    for (unsigned i=0; i<4; ++i) {
        t.diffuse[i] = {r.u8(), r.u8(), r.u8(), r.u8()};
        t.diffuse[i].a = static_cast<std::uint8_t>((t.diffuse[i].a * d.alpha[i]) >> 8);
        t.additive[i] = {r.u8(), r.u8(), r.u8(), 0};
    }
    std::array<float,7> values{};
    unsigned seen = 0;
    while (!r.done()) {
        auto p = property(r);
        if (p.id == 51) { p.expect(9); t.layer = p.text; }
        if (p.id >= 39 && p.id <= 45) {
            p.expect(8);
            if (!std::isfinite(p.number) || std::abs(p.number) > 10000000)
                throw std::runtime_error("unsupported tile transform at instance " + std::to_string(index));
            auto k = p.id - 39;
            values[k] = p.number;
            seen |= 1u << k;
        }
    }
    if (seen != 127 || values[4] <= 0 || values[5] <= 0 || t.layer.empty())
        throw std::runtime_error("incomplete or unsupported tile transform at instance " + std::to_string(index));
    t.x=values[0]; t.y=values[1]; t.ox=values[2]; t.oy=values[3]; t.width=values[4]; t.height=values[5];
    t.angle=values[6];
    return t;
}

std::uint8_t rounded(double n) {
    return static_cast<std::uint8_t>(std::clamp(std::lround(n), 0L, 255L));
}
void over(Pixel& dst, Pixel src, bool light=false) {
    if (!light) { blend_over(dst,src); return; }
    auto add=[&](int base,int glow) { return std::uint8_t(std::min(255,base+glow*src.a/255)); };
    dst.r=add(dst.r,src.r);
    dst.g=add(dst.g,src.g);
    dst.b=add(dst.b,src.b);
}

// Per-corner vertex colour (0x4085db): the texel is multiplied by the diffuse colour and the additive colour
// is added, both interpolated over the Windows quad's TL-TR-BR and BR-BL-TL triangles (not a bilinear patch).
// Built once per quad; it evaluates exactly the same expressions as a per-pixel evaluation would.
class Shader {
    enum { plain, uniform, corners } mode=plain;
    unsigned dc[4]{}, ac[3]{};               // uniform diffuse r,g,b,a and additive r,g,b
    double d[4][4]{}, a[3][4]{};              // [channel][corner tl,tr,br,bl]
    static std::uint8_t mix(unsigned x, unsigned c, unsigned add) {
        // round(x*c/255 + add) in integers: x*c/255 is never exactly k+1/2, so this matches the doubles.
        unsigned n=(2*(x*c+255*add)+255)/510;
        return std::uint8_t(n>255 ? 255 : n);
    }
public:
    explicit Shader(const Tile& t) {
        bool same=true;
        for (int k=0;k<4;++k) {
            const Pixel& p=t.diffuse[k];
            const Pixel& q=t.additive[k];
            d[0][k]=p.r; d[1][k]=p.g; d[2][k]=p.b; d[3][k]=p.a;
            a[0][k]=q.r; a[1][k]=q.g; a[2][k]=q.b;
            const Pixel& p0=t.diffuse[0];
            const Pixel& q0=t.additive[0];
            same=same && p.r==p0.r && p.g==p0.g && p.b==p0.b && p.a==p0.a && q.r==q0.r && q.g==q0.g && q.b==q0.b;
        }
        const Pixel& p0=t.diffuse[0];
        const Pixel& q0=t.additive[0];
        dc[0]=p0.r; dc[1]=p0.g; dc[2]=p0.b; dc[3]=p0.a;
        ac[0]=q0.r; ac[1]=q0.g; ac[2]=q0.b;
        if (!same) mode=corners;
        else if (dc[0]!=255 || dc[1]!=255 || dc[2]!=255 || dc[3]!=255 || ac[0] || ac[1] || ac[2]) mode=uniform;
    }
    Pixel operator()(Pixel s, double u, double v) const {
        if (mode==plain) return s;
        if (mode==uniform) return {mix(s.r,dc[0],ac[0]),mix(s.g,dc[1],ac[1]),mix(s.b,dc[2],ac[2]),mix(s.a,dc[3],0)};
        double w0, w1, w2;
        int side;
        if (u>=v) { w0=1-u; w1=u-v; w2=v; side=1; } else { w0=1-v; w1=v-u; w2=u; side=3; }
        auto shade=[&](const double* c) { return c[0]*w0+c[side]*w1+c[2]*w2; };
        auto color=[&](std::uint8_t x, int ch) { return rounded(x*shade(d[ch])/255+shade(a[ch])); };
        return {color(s.r,0),color(s.g,1),color(s.b,2),rounded(s.a*shade(d[3])/255)};
    }
};

// Reused per-thread scratch for per-column texture lookups.
template<class T> std::vector<T>& scratch(std::size_t n) {
    thread_local std::vector<T> buffer;
    if (buffer.size()<n) buffer.resize(n);
    return buffer;
}

// Draws the parallelogram p00 + u*(p10-p00) + v*(p01-p00), u,v in [0,1), in world coordinates.
void draw_parallelogram(Image& out, Rect view, const Tile& t, const Image& img, double p00x, double p00y,
                        double p10x, double p10y, double p01x, double p01y) {
    const double ax=p10x-p00x, ay=p10y-p00y, bx=p01x-p00x, by=p01y-p00y, det=ax*by-ay*bx;
    if (std::abs(det)<1e-9) return;
    const double xs[]={p00x,p10x,p01x,p10x+bx}, ys[]={p00y,p10y,p01y,p10y+by};
    auto edge=[](double v, int limit){ return int(std::clamp(std::floor(v),0.0,double(limit))); };
    int x0=edge(*std::min_element(xs,xs+4)-view.x,view.w), x1=edge(*std::max_element(xs,xs+4)-view.x+1,view.w);
    int y0=edge(*std::min_element(ys,ys+4)-view.y,view.h), y1=edge(*std::max_element(ys,ys+4)-view.y+1,view.h);
    const Shader shade(t);
    for (int y=out.first_sample(y0); y<y1; y+=out.step()) {
        double py=y+0.5+view.y-p00y;
        // u and v are linear along the row; visit only the span where both can lie in [0,1), plus a pixel
        // either side, and keep the exact per-pixel test.
        double lo=-1e300, hi=1e300;
        bool empty=false;
        auto limit=[&](double slope, double base) {
            if (slope==0) { empty=empty || base<0 || base>=1; return; }
            double e0=-base/slope, e1=(1-base)/slope;
            lo=std::max(lo,std::min(e0,e1));
            hi=std::min(hi,std::max(e0,e1));
        };
        limit(by/det,-py*bx/det);
        limit(-ay/det,ax*py/det);
        if (empty || hi<lo) continue;
        double shift=p00x-view.x-0.5;
        int xa=std::max(x0,int(std::floor(std::max(lo+shift,-1e9)))-1);
        int xb=std::min(x1,int(std::ceil(std::min(hi+shift,1e9)))+2);
        Pixel* row=out.pixels.data()+std::size_t(y)*out.w;
        for (int x=out.first_sample(xa); x<xb; x+=out.step()) {
            double px=x+0.5+view.x-p00x;
            double u=(px*by-py*bx)/det, v=(ax*py-ay*px)/det;
            if (u<0 || u>=1 || v<0 || v>=1) continue;
            int sx=std::min(img.w-1,int(u*img.w)), sy=std::min(img.h-1,int(v*img.h));
            if (t.flip_x) sx=img.w-1-sx;
            if (t.flip_y) sy=img.h-1-sy;
            Pixel s=img.pixels[std::size_t(sy)*img.w+sx];
            if (s.a) over(row[x],shade(s,u,v),t.light);
        }
    }
}
}

// Positive degrees turn counter-clockwise on screen (Game.exe 0x40782c: world = anchor + (c*u + s*v, -s*u + c*v)).
void draw_shaped(Image& out, Rect view, const Tile& t, const Image& img, Shift shift, int edge) {
    if (out.w!=view.w || out.h!=view.h) throw std::runtime_error("quad viewport mismatch");
    if (edge<0 || edge>3) throw std::runtime_error("invalid quad edge");
    // cSkewTile: definition flags 0x100 (flip_y) swap edges 0/2 and 0x80 (flip_x) swap 1/3.
    if (t.flip_y && edge%2==0) edge=2-edge;
    if (t.flip_x && edge%2==1) edge=4-edge;
    double cx[]={t.ox,t.ox+t.width,t.ox+t.width,t.ox}, cy[]={t.oy,t.oy,t.oy+t.height,t.oy+t.height};
    for (int corner : {edge,(edge+1)%4}) { cx[corner]+=shift.x; cy[corner]+=shift.y; }
    const double rad=t.angle*3.14159265358979323846/180, c=std::cos(rad), s=std::sin(rad);
    auto wx=[&](int i){ return t.x+cx[i]*c+cy[i]*s; };
    auto wy=[&](int i){ return t.y-cx[i]*s+cy[i]*c; };
    draw_parallelogram(out,view,t,img,wx(0),wy(0),wx(1),wy(1),wx(3),wy(3));
}


Map read_map(const Bytes& bytes) {
    Reader r(bytes);
    for (char c : std::string("MAP_V3.0")) if (r.u8() != c) throw std::runtime_error("invalid MAP magic");
    if (r.u8() != 4) throw std::runtime_error("expected MAP revision 4");
    Map m{};
    m.environment=r.u8();
    m.collect_all=r.u8()!=0;
    m.time_limit=r.u16();
    r.skip(60+128);
    m.width = static_cast<std::int32_t>(r.u32());
    m.height = static_cast<std::int32_t>(r.u32());
    unsigned defs = r.u16();
    for (unsigned i=0; i<defs; ++i) m.definitions.push_back(r.block());
    m.first_count = r.u16(); m.second_count = r.u16();
    for (unsigned i=0; i<m.first_count+m.second_count; ++i) {
        auto b = r.block();
        if (b.tag >= defs) throw std::runtime_error("instance refers to missing definition");
        m.instances.push_back(b);
    }
    unsigned layers = r.u16();
    for (unsigned i=0; i<layers; ++i) { r.block(); m.layers.push_back(r.block()); }
    if (!r.done()) throw std::runtime_error("unexpected data after MAP layers");
    return m;
}

std::vector<Segment> read_wrf(const Bytes& bytes) {
    Reader r(bytes);
    if (r.u8() != 3) throw std::runtime_error("expected WRF revision 3");
    auto n = r.u32();
    if (std::uint64_t(n)*21 != bytes.size()-5) throw std::runtime_error("inconsistent WRF length");
    std::vector<Segment> out;
    out.reserve(n);
    for (unsigned i=0; i<n; ++i) out.push_back({r.f32(),r.f32(),r.f32(),r.f32(),r.f32(),r.u8()});
    return out;
}

std::vector<Tile> read_terrain(const Bytes& bytes, const Map& m) {
    std::vector<std::optional<Definition>> defs(m.definitions.size());
    std::vector<bool> seen(m.instances.size());
    std::vector<Tile> result;
    for (const auto& b : m.layers) {
        Reader r(bytes,b.payload,b.end);
        r.skip(30);
        auto name = r.text();
        if (name != "tiles" && name != "tiles_border") continue;
        unsigned count = r.u16();
        for (unsigned j=0; j<count; ++j) {
            unsigned id = r.u16();
            if (!id || id > m.instances.size() || seen[id-1]) throw std::runtime_error("invalid or repeated terrain layer member");
            seen[id-1] = true;
            const auto& instance = m.instances[id-1];
            const auto& prototype = m.definitions.at(instance.tag);
            if (prototype.tag != 200) throw std::runtime_error("unsupported non-static terrain member");
            auto& d = defs[instance.tag];
            if (!d) d = read_definition(bytes,prototype);
            auto tile = read_tile(bytes,instance,*d,id-1);
            if (tile.layer != name) throw std::runtime_error("terrain layer name mismatch");
            if (tile.angle != 0)
                throw std::runtime_error("incomplete or unsupported tile transform at instance " + std::to_string(id-1));
            result.push_back(std::move(tile));
        }
    }
    if (result.empty()) throw std::runtime_error("map has no supported terrain layers");
    return result;
}

Point detail::placed_anchor(const Bytes& bytes, Block instance, unsigned index, const std::string& layer) {
    auto marker=read_tile(bytes,instance,Definition{},index);
    if (marker.layer!=layer) throw std::runtime_error("unexpected placement layer: "+marker.layer);
    if (marker.angle!=0) throw std::runtime_error("rotated actor placement at instance "+std::to_string(index));
    return {marker.x,marker.y};
}

Tile detail::read_quad(const Bytes& bytes, const Map& map, unsigned index) {
    const auto& instance=map.instances.at(index);
    return read_tile(bytes,instance,read_definition(bytes,map.definitions.at(instance.tag)),index);
}

std::vector<SceneryLayer> read_scenery_layers(const Bytes& bytes, const Map& map) {
    std::vector<std::optional<Definition>> defs(map.definitions.size());
    std::vector<bool> seen(map.instances.size());
    std::vector<SceneryLayer> layers;
    OriginalRand rng;
    for (const auto& block : map.layers) {
        Reader r(bytes,block.payload,block.end);
        r.skip(30);
        auto& layer=layers.emplace_back();
        layer.name=r.text();
        std::vector<unsigned> members(r.u16());
        for (auto& id : members) {
            id=r.u16();
            if (!id || id>map.instances.size() || seen[id-1]) throw std::runtime_error("invalid or repeated layer member");
            seen[id-1]=true;
        }
        while (!r.done()) {
            auto p=property(r);
            if (p.id==46) { p.expect(6); layer.flag46=p.integer!=0; }
            if (p.id==49 || p.id==50) {
                p.expect(7);
                float f;
                static_assert(sizeof f==sizeof p.integer);
                std::memcpy(&f,&p.integer,sizeof f);
                if (!std::isfinite(f) || std::abs(f)>16) throw std::runtime_error("invalid layer scroll factor");
                (p.id==49 ? layer.scroll_x : layer.scroll_y)=f;
            }
        }
        for (auto id : members) {
            const auto& instance=map.instances[id-1];
            const auto& prototype=map.definitions.at(instance.tag);
            if (!is_scenery_type(prototype.tag)) continue;
            auto& d=defs[instance.tag];
            if (!d) d=read_definition(bytes,prototype);
            auto& q=layer.quads.emplace_back();
            q.tile=read_tile(bytes,instance,*d,id-1);
            q.type=prototype.tag;
            if (q.type==205) q.stream.texture=d->secondary;
            if (q.tile.layer!=layer.name) throw std::runtime_error("scenery layer name mismatch");
            if (q.type!=200) animate(q,detail::numeric_properties(bytes,instance),rng);
        }
    }
    return layers;
}

Point read_player_spawn(const Bytes& bytes, const Map& map) {
    std::optional<Point> spawn;
    for (unsigned i=0; i<map.instances.size(); ++i) {
        const auto& b = map.instances[i];
        if (map.definitions.at(b.tag).tag != 1001) continue;
        if (spawn) throw std::runtime_error("multiple player starts");
        spawn = detail::placed_anchor(bytes,b,i,"player");
    }
    if (!spawn) throw std::runtime_error("no player start in map");
    return *spawn;
}

Image::Image(int width, int height) : w(width), h(height) {
    if (w<=0 || h<=0 || std::uint64_t(w)*h > 64u*1024*1024)
        throw std::runtime_error("invalid or oversized image");
    pixels.resize(std::size_t(w)*h);
}

void apply_mask(Image& img, const Bytes& tga) {
    Reader r(tga);
    unsigned id = r.u8(), cmap = r.u8(), type = r.u8();
    r.skip(9);
    unsigned w = r.u16(), h = r.u16(), depth = r.u8(), flags = r.u8();
    const bool bgra=type==2 && depth==32;
    if (cmap || (!bgra && (type!=3 || depth!=8)) || (flags & 0xc0) || int(w)!=img.w || int(h)!=img.h)
        throw std::runtime_error("expected matching uncompressed grayscale TGA mask");
    r.skip(id);
    for (unsigned y=0; y<h; ++y) for (unsigned x=0; x<w; ++x) {
        unsigned row = flags & 32 ? y : h-1-y, col = flags & 16 ? w-1-x : x;
        auto alpha=r.u8();
        if (bgra) {
            // The crown's mask stores coverage in all three colour channels, with opaque alpha.
            if (r.u8()!=alpha || r.u8()!=alpha) throw std::runtime_error("TGA mask is not grayscale");
            r.skip(1);
        }
        img.pixels[std::size_t(row)*w+col].a=alpha;
    }
}

Rect bounds(const std::vector<Tile>& tiles) {
    if (tiles.empty()) throw std::runtime_error("no terrain to render");
    int x=std::numeric_limits<int>::max(), y=x, right=std::numeric_limits<int>::min(), bottom=right;
    for (const auto& t : tiles) {
        x=std::min(x,int(std::floor(t.x+t.ox))); y=std::min(y,int(std::floor(t.y+t.oy)));
        right=std::max(right,int(std::ceil(t.x+t.ox+t.width))); bottom=std::max(bottom,int(std::ceil(t.y+t.oy+t.height)));
    }
    return {x,y,right-x,bottom-y};
}

Image render(const std::vector<Tile>& tiles, Rect view, const LoadSprite& load) {
    Image out(view.w,view.h);
    draw_tiles(out,view,tiles,load);
    return out;
}

void draw_tiles(Image& out, Rect view, const std::vector<Tile>& tiles, const LoadSprite& load) {
    if (out.w!=view.w || out.h!=view.h) throw std::runtime_error("tile viewport mismatch");
    for (const auto& t : tiles) {
        if (t.angle != 0) {
            // Cull by the rotated quad's circumscribed square before loading the texture.
            double reach=std::hypot(std::max(std::abs(t.ox),std::abs(t.ox+t.width)),std::max(std::abs(t.oy),std::abs(t.oy+t.height)));
            if (t.x+reach<view.x || t.x-reach>view.x+view.w || t.y+reach<view.y || t.y-reach>view.y+view.h) continue;
            draw_shaped(out,view,t,load(t.sprite),{},0);
            continue;
        }
        double left = double(t.x+t.ox)-view.x, top = double(t.y+t.oy)-view.y;
        auto edge = [](double v, int limit){ return int(std::clamp(std::ceil(v-0.5),0.0,double(limit))); };
        int x0=edge(left,view.w), x1=edge(left+t.width,view.w), y0=edge(top,view.h), y1=edge(top+t.height,view.h);
        if (x1<=x0 || y1<=y0) continue;
        const auto& img = load(t.sprite);
        auto wrap = [](int n, int size){ int mod = n%size; return mod<0 ? mod+size : mod; };
        // The texel column and u depend only on x, the texel row and v only on y.
        auto& us=scratch<double>(std::size_t(x1-x0));
        auto& sxs=scratch<int>(std::size_t(x1-x0));
        for (int x=x0; x<x1; ++x) {
            double u=(x+0.5-left)/t.width;
            int sx=t.repeat ? wrap(int(std::floor(x+0.5+view.x)),img.w) : int(u*img.w);
            if (t.flip_x) sx=img.w-1-sx;
            us[x-x0]=u;
            sxs[x-x0]=sx;
        }
        const Shader shade(t);
        for (int y=out.first_sample(y0); y<y1; y+=out.step()) {
            double v=(y+0.5-top)/t.height;
            int sy=t.repeat ? wrap(int(std::floor(y+0.5+view.y)),img.h) : int(v*img.h);
            if (t.flip_y) sy=img.h-1-sy;
            const Pixel* texels=img.pixels.data()+std::size_t(sy)*img.w;
            Pixel* row=out.pixels.data()+std::size_t(y)*out.w;
            for (int x=out.first_sample(x0); x<x1; x+=out.step()) {
                Pixel s=texels[sxs[x-x0]];
                if (s.a) over(row[x],shade(s,us[x-x0],v),t.light);
            }
        }
    }
}

Image decode_tga(const Bytes& tga) {
    Reader r(tga);
    unsigned id=r.u8(), cmap=r.u8(), type=r.u8();
    unsigned first=r.u16(), count=r.u16(), entry=r.u8();
    r.skip(4);
    unsigned w=r.u16(), h=r.u16(), depth=r.u8(), flags=r.u8();
    if (!w || !h || (flags & 0xc0)) throw std::runtime_error("unsupported TGA layout");
    r.skip(id);
    std::vector<Pixel> palette;
    if (cmap) {
        if (cmap!=1 || (entry!=24 && entry!=32)) throw std::runtime_error("unsupported TGA palette");
        palette.resize(first+count);
        for (unsigned i=0;i<count;++i) {
            auto& p=palette[first+i];
            p.b=r.u8(); p.g=r.u8(); p.r=r.u8(); p.a=entry==32 ? r.u8() : 255;
        }
    }
    if (!((type==1 && cmap && depth==8) || (type==2 && (depth==24 || depth==32)) || (type==3 && depth==8)))
        throw std::runtime_error("unsupported TGA image type");
    Image img{int(w),int(h)};
    for (unsigned y=0; y<h; ++y) for (unsigned x=0; x<w; ++x) {
        unsigned row = flags & 32 ? y : h-1-y, col = flags & 16 ? w-1-x : x;
        Pixel p{};
        if (type==1) {
            unsigned index=r.u8();
            if (index>=palette.size()) throw std::runtime_error("TGA palette index out of range");
            p=palette[index];
        } else if (type==2) {
            p.b=r.u8(); p.g=r.u8(); p.r=r.u8(); p.a=depth==32 ? r.u8() : 255;
        } else {
            p.r=p.g=p.b=r.u8(); p.a=255;
        }
        img.pixels[std::size_t(row)*w+col]=p;
    }
    return img;
}

void composite(Image& target, const Image& source, int sx, int sy) {
    if (sx<0 || sy<0 || std::int64_t(sx)+target.w>source.w || std::int64_t(sy)+target.h>source.h)
        throw std::runtime_error("composited region outside source image");
    for (int y=0; y<target.h; ++y) {
        const auto* src=source.pixels.data()+std::size_t(sy+y)*source.w+sx;
        auto* dst=target.pixels.data()+std::size_t(y)*target.w;
        for (int x=0; x<target.w; ++x) over(dst[x],src[x]);
    }
}

void draw_player_frame(Image& out, Rect view, Point anchor, const Image& strip, int frames, int frame,
                       int offset_x, int offset_y, bool face_left, int opacity) {
    if (out.w != view.w || out.h != view.h) throw std::runtime_error("player viewport mismatch");
    if (frames <= 0 || strip.h % frames != 0 || frame<0 || frame>=frames)
        throw std::runtime_error("invalid hero strip or animation frame");
    if (opacity<=0) return;
    opacity=std::min(opacity,255);
    const auto left = std::lround(anchor.x) + std::int64_t(offset_x) - view.x;
    const auto top = std::lround(anchor.y) + std::int64_t(offset_y) - view.y;
    int h = strip.h / frames;
    for (auto y=std::max<std::int64_t>(0,-top); y<std::min<std::int64_t>(h,out.h-top); ++y)
        for (auto x=std::max<std::int64_t>(0,-left); x<std::min<std::int64_t>(strip.w,out.w-left); ++x) {
            auto src=strip.pixels[std::size_t(y+frame*h)*strip.w+(face_left?strip.w-1-x:x)];
            if (opacity<255) src.a=std::uint8_t((src.a*opacity+127)/255);
            over(out.pixels[std::size_t(top+y)*out.w+left+x],src);
        }
}

void draw_standing_player(Image& out, Rect view, const StandingPlayer& player, const Image& strip) {
    draw_player_frame(out,view,player.rest,strip,player.frames,0,player.offset_x,player.offset_y,false);
}
}
