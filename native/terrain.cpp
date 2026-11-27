#include "terrain.hpp"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <limits>
#include <map>
#include <optional>
#include <stdexcept>

namespace ag {
namespace {
class Reader {
    const Bytes& b;
    std::size_t end;
public:
    std::size_t pos;
    Reader(const Bytes& bytes, std::size_t start, std::size_t stop)
        : b(bytes), end(stop), pos(start) {
        if (start > stop || stop > b.size()) throw std::runtime_error("invalid record bounds");
    }
    explicit Reader(const Bytes& bytes) : Reader(bytes, 0, bytes.size()) {}
    bool done() const { return pos == end; }
    void need(std::size_t n) const {
        if (n > end - pos) throw std::runtime_error("truncated field at byte " + std::to_string(pos));
    }
    void skip(std::size_t n) { need(n); pos += n; }
    std::uint8_t u8() { need(1); return b[pos++]; }
    unsigned u16() { unsigned lo = u8(); return lo | (unsigned(u8()) << 8); }
    std::uint32_t u32() { auto lo = u16(); return lo | (std::uint32_t(u16()) << 16); }
    float f32() {
        static_assert(sizeof(float) == 4 && std::numeric_limits<float>::is_iec559);
        auto bits = u32();
        float value;
        std::memcpy(&value, &bits, sizeof(value));
        return value;
    }
    std::string text() {
        auto start = pos;
        while (u8() != 0) {}
        return std::string(b.begin() + start, b.begin() + pos - 1);
    }
    Block block() {
        auto start = pos;
        auto size = u32();
        auto tag = u16();
        if (size < 6 || size > end - start)
            throw std::runtime_error("bad record length at byte " + std::to_string(start));
        Block result{pos, start + size, tag};
        pos = result.end;
        return result;
    }
};

struct Property {
    unsigned id, type;
    std::uint32_t integer{};
    float number{};
    std::string text;
    void expect(unsigned t) const {
        if (type != t) throw std::runtime_error("wrong type for property " + std::to_string(id));
    }
};
Property property(Reader& r) {
    Property p{r.u16(), r.u8(), 0, 0, {}};
    switch (p.type) {
        case 1: case 4: case 7: p.integer = r.u32(); break;
        case 2: case 5: p.integer = r.u16(); break;
        case 3: case 6: p.integer = r.u8(); break;
        case 8: p.number = r.f32(); break;
        case 9: p.text = r.text(); break;
        default: throw std::runtime_error("unknown property encoding " + std::to_string(p.type));
    }
    return p;
}

struct Definition {
    std::string key;
    bool flip_x{}, flip_y{}, repeat{};
    std::array<unsigned,4> alpha{255,255,255,255};
};

// Accept only a literal asset key, never interpret a map string as a host path.
std::string terrain_key(std::string s) {
    for (auto& ch : s) {
        if (ch >= 'A' && ch <= 'Z') ch += 'a' - 'A';
        if (ch == '\\') ch = '/';
    }
    if (s.size() <= 9 || s.compare(0,5,"data/") != 0 || s.substr(s.size()-4) != ".tga")
        throw std::runtime_error("invalid terrain sprite key: " + s);
    auto key = s.substr(5,s.size()-9);
    if (key.front()=='/' || key.back()=='/' || key.find("//")!=std::string::npos ||
        key.find_first_not_of("abcdefghijklmnopqrstuvwxyz0123456789_-/") != std::string::npos)
        throw std::runtime_error("invalid sprite path components: " + s);
    return key;
}

Definition read_definition(const Bytes& bytes, Block b) {
    Reader r(bytes,b.payload,b.end);
    Definition d;
    while (!r.done()) {
        auto p = property(r);
        if (p.id == 12) { p.expect(9); d.key = terrain_key(p.text); }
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
    if (seen != 127 || values[6] != 0 || values[4] <= 0 || values[5] <= 0 || t.layer.empty())
        throw std::runtime_error("incomplete or unsupported tile transform at instance " + std::to_string(index));
    t.x=values[0]; t.y=values[1]; t.ox=values[2]; t.oy=values[3]; t.width=values[4]; t.height=values[5];
    return t;
}

std::uint8_t rounded(double n) {
    return static_cast<std::uint8_t>(std::clamp(std::lround(n), 0L, 255L));
}
double shade(const std::array<Pixel,4>& colors, std::uint8_t Pixel::*channel, double u, double v) {
    // The Windows quad is TL-TR-BR and BR-BL-TL, not a bilinear patch.
    double tl = colors[0].*channel, tr = colors[1].*channel, br = colors[2].*channel, bl = colors[3].*channel;
    return u >= v ? tl*(1-u)+tr*(u-v)+br*v : tl*(1-v)+bl*(v-u)+br*u;
}
void over(Pixel& dst, Pixel src) {
    if (src.a == 0) return;
    if (dst.a == 0 || src.a == 255) { dst = src; return; }
    unsigned s = src.a*255u, d = dst.a*(255u-src.a), a = s+d;
    auto blend = [&](unsigned x, unsigned y) { return std::uint8_t((x*s + y*d + a/2)/a); };
    dst = {blend(src.r,dst.r),blend(src.g,dst.g),blend(src.b,dst.b),std::uint8_t((a+127)/255)};
}
}

Map read_map(const Bytes& bytes) {
    Reader r(bytes);
    for (char c : std::string("MAP_V3.0")) if (r.u8() != c) throw std::runtime_error("invalid MAP magic");
    if (r.u8() != 4) throw std::runtime_error("expected MAP revision 4");
    r.skip(64+128);
    Map m{};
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
            result.push_back(std::move(tile));
        }
    }
    if (result.empty()) throw std::runtime_error("map has no supported terrain layers");
    return result;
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
    if (cmap || type != 3 || depth != 8 || (flags & 0xc0) || int(w)!=img.w || int(h)!=img.h)
        throw std::runtime_error("expected matching uncompressed 8-bit grayscale TGA mask");
    r.skip(id);
    for (unsigned y=0; y<h; ++y) for (unsigned x=0; x<w; ++x) {
        unsigned row = flags & 32 ? y : h-1-y, col = flags & 16 ? w-1-x : x;
        img.pixels[std::size_t(row)*w+col].a = r.u8();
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
    std::map<std::string,Image> sprites;
    for (const auto& t : tiles) {
        double left = double(t.x+t.ox)-view.x, top = double(t.y+t.oy)-view.y;
        auto edge = [](double v, int limit){ return int(std::clamp(std::ceil(v-0.5),0.0,double(limit))); };
        int x0=edge(left,view.w), x1=edge(left+t.width,view.w), y0=edge(top,view.h), y1=edge(top+t.height,view.h);
        if (x1<=x0 || y1<=y0) continue;
        auto it = sprites.find(t.sprite);
        if (it == sprites.end()) it = sprites.emplace(t.sprite,load(t.sprite)).first;
        const auto& img = it->second;
        auto wrap = [](int n, int size){ int mod = n%size; return mod<0 ? mod+size : mod; };
        for (int y=y0; y<y1; ++y) for (int x=x0; x<x1; ++x) {
            double u=(x+0.5-left)/t.width, v=(y+0.5-top)/t.height;
            int sx=t.repeat ? wrap(int(std::floor(x+0.5+view.x)),img.w) : int(u*img.w);
            int sy=t.repeat ? wrap(int(std::floor(y+0.5+view.y)),img.h) : int(v*img.h);
            if (t.flip_x) sx=img.w-1-sx;
            if (t.flip_y) sy=img.h-1-sy;
            auto s = img.pixels[std::size_t(sy)*img.w+sx];
            auto color=[&](std::uint8_t Pixel::*c) { return rounded((s.*c)*shade(t.diffuse,c,u,v)/255+shade(t.additive,c,u,v)); };
            Pixel lit{color(&Pixel::r),color(&Pixel::g),color(&Pixel::b),rounded(s.a*shade(t.diffuse,&Pixel::a,u,v)/255)};
            over(out.pixels[std::size_t(y)*out.w+x],lit);
        }
    }
    return out;
}
}
