#pragma once

#include "player.hpp"

#include <cmath>
#include <cstring>
#include <limits>
#include <map>
#include <stdexcept>

namespace ag::detail {
Point placed_anchor(const Bytes& bytes, Block instance, unsigned index, const std::string& layer);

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
inline Property property(Reader& r) {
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

inline double number(const Property& p) {
    switch (p.type) {
        case 8: return p.number;
        case 7: { float f; std::memcpy(&f,&p.integer,sizeof f); return f; }
        case 4: return std::int32_t(p.integer);
        case 5: return std::int16_t(p.integer);
        case 9: throw std::runtime_error("text property "+std::to_string(p.id)+" used as a number");
        default: return p.integer;
    }
}

// Some MAP offsets are encoded as unsigned words even when the displacement is negative.
inline float signed_offset(double value) {
    if (value< -32768 || value>65535) throw std::runtime_error("invalid signed MAP offset");
    return float(value>32767 ? value-65536 : value);
}

// The numeric properties of a placed instance, after its 30-byte colour prefix.
inline std::map<unsigned,double> numeric_properties(const Bytes& bytes, Block instance) {
    Reader r(bytes,instance.payload,instance.end);
    r.skip(30);
    std::map<unsigned,double> values;
    while (!r.done()) {
        auto p=property(r);
        if (p.type==9) continue;
        double v=number(p);
        if (!std::isfinite(v) || std::abs(v)>1e7) throw std::runtime_error("invalid property "+std::to_string(p.id));
        values[p.id]=v;
    }
    return values;
}

// The sprite quad of any placed instance: its definition's sprite and flags plus the instance transform.
Tile read_quad(const Bytes& bytes, const Map& map, unsigned index);

// Layer member IDs are one-based; an instance's definition index is zero-based.
template<class Visit>
void visit_layer_type(const Bytes& bytes, const Map& map, const std::string& name,
                      unsigned type, Visit visit) {
    std::vector<bool> seen(map.instances.size());
    for (auto block : map.layers) {
        Reader layer(bytes,block.payload,block.end);
        layer.skip(30);
        if (layer.text()!=name) continue;
        unsigned count=layer.u16();
        for (unsigned i=0;i<count;++i) {
            unsigned id=layer.u16();
            if (!id || id>map.instances.size() || seen[id-1])
                throw std::runtime_error("invalid "+name+" layer member");
            seen[id-1]=true;
            auto instance=map.instances[id-1];
            if (map.definitions.at(instance.tag).tag==type) visit(id-1,instance);
        }
    }
}
}
