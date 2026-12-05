#pragma once

#include "player.hpp"

#include <cstring>
#include <limits>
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
