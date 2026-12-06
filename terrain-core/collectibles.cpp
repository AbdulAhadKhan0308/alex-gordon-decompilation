#include "collectibles.hpp"
#include "animation_ini.hpp"
#include "map_reader.hpp"
#include "player.hpp"

#include <array>
#include <cmath>
#include <map>
#include <optional>
#include <stdexcept>
#include <string_view>

namespace ag {
namespace {
constexpr unsigned lucky_star=18;
struct Placement { unsigned kind, star_bit; float x, y; };

std::optional<Placement> placement(const Bytes& bytes, Block instance) {
    detail::Reader f(bytes, instance.payload, instance.end);
    f.skip(30); // Two-byte prefix, then four sets of RGBA + additive RGB.
    std::optional<float> x, y;
    std::optional<unsigned> kind, slot;
    bool coins_layer = false;
    float angle = 0;
    while (!f.done()) {
        auto p = detail::property(f);
        if (p.id == 39 || p.id == 40 || p.id == 45) {
            p.expect(8);
            if (!std::isfinite(p.number) || std::abs(p.number)>10000000)
                throw std::runtime_error("invalid collectible transform");
            if (p.id == 39) x = p.number;
            else if (p.id == 40) y = p.number;
            else angle = p.number;
        } else if (p.id == 51) {
            p.expect(9);
            coins_layer = p.text == "coins";
        } else if (p.id == 75) {
            p.expect(6);
            kind = p.integer;
        } else if (p.id == 157) {
            p.expect(5);
            slot = p.integer;
        }
    }
    if (!kind) throw std::runtime_error("missing collectible subtype");
    if (*kind > 1 && *kind!=lucky_star) return std::nullopt;
    if (!x || !y || angle != 0 || !coins_layer) throw std::runtime_error("unsupported collectible placement");
    if (*kind==lucky_star && (!slot || *slot>=3)) throw std::runtime_error("invalid level star slot");
    return Placement{*kind,*kind==lucky_star ? 1u<<*slot : 0u,*x,*y};
}

Collectible prototype(const detail::AnimationIni& ini, std::string_view section) {
    Collectible c{};
    c.sprite = sprite_key(ini.value("name",section));
    c.frames = ini.integer("frames",section,1,32767);
    c.duration_ticks = ini.integer("time",section,10,32767)/10;
    c.offset_x = ini.integer("sprx",section);
    c.offset_y = ini.integer("spry",section);
    c.body = {ini.integer("bbx",section), ini.integer("bby",section),
              ini.integer("bbxs",section,1,32767), ini.integer("bbys",section,1,32767)};
    c.score = unsigned(ini.integer("score",section,0,65535));
    return c;
}
}

LevelCollectibles read_collectibles(const Bytes& bytes, const Map& map, const Bytes& ini) {
    detail::AnimationIni config(ini,"collectible",{"coin_small","coin_big","lucky_star"});
    constexpr std::array<std::string_view,3> sections{"coin_small","coin_big","lucky_star"};
    std::array<std::optional<Collectible>,3> styles;
    LevelCollectibles level;
    detail::visit_layer_type(bytes,map,"coins",1103,[&](unsigned index, Block instance) {
        auto p = placement(bytes,instance);
        if (!p) return;
        // Property 75 selects the bonus descriptor, not the MAP editor sprite.
        unsigned which=p->star_bit ? 2 : p->kind;
        auto& style = styles[which];
        if (!style) style = prototype(config,sections[which]);
        if (p->star_bit) {
            if (level.star_slots & p->star_bit) throw std::runtime_error("duplicate level star slot");
            level.star_slots |= p->star_bit;
        } else ++level.total_coins;
        level.items.push_back(*style);
        auto& c = level.items.back();
        c.instance = index;
        c.star_bit = p->star_bit;
        c.x = p->x;
        c.y = p->y;
    });
    level.drop_styles={prototype(config,"coin_small"),prototype(config,"coin_big")};
    return level;
}

void LevelCollectibles::drop(Point at, int count, int a0, int a1, std::uint32_t& rng) {
    if (drop_styles.size()!=2) throw std::runtime_error("collectible drop styles not loaded");
    auto rand15=[&]{ rng=rng*214013u+2531011u; return int((rng>>16)&0x7fff); };
    constexpr double pi=3.14159265358979323846;
    for (int i=0;i<count;++i) {
        // turtle.ini mix per 1000: life 5, armor 20, coin_big 100, coin_small the rest.
        // Port choice: life and armor become small coins until those pickups exist.
        Collectible c=drop_styles[rand15()%1000<100 ? 1 : 0];
        double angle=(a0+(a1-a0)*(rand15()/32768.0))*pi/180;
        // Port inference from footage 3:34: coins peak 100-150 px up and land within about 150 px.
        double speed=9+4*(rand15()/32768.0);
        c.instance=~0u;
        c.x=at.x;
        c.y=at.y;
        c.vx=float(std::cos(angle)*speed);
        c.vy=float(-std::sin(angle)*speed);
        c.loose=true;
        items.push_back(c);
    }
}

void LevelCollectibles::step_loose(const std::vector<Segment>& lines) {
    for (auto& c : items) {
        if (!c.loose || c.collected) continue;
        ++c.age;
        c.vy+=0.5f;
        Point at{c.x,c.y}, v{c.vx*0.95f,c.vy};
        if (move_body(at,v,c.body,lines)) v.x*=0.8f;
        c.x=at.x; c.y=at.y; c.vx=v.x; c.vy=v.y;
    }
}

void LevelCollectibles::collect(Rect p) {
    if (p.w < 0 || p.h < 0) throw std::runtime_error("negative player contact box");
    if (p.w == 0 || p.h == 0) return;
    for (auto& c : items) {
        // Port choice: a short delay so a burst is visible before Alex, standing on the spot, sweeps it up.
        if (c.loose && c.age<25) continue;
        double x = double(c.x) + c.body.x, y = double(c.y) + c.body.y;
        if (c.collected || x >= double(p.x)+p.w || y >= double(p.y)+p.h ||
            x+c.body.w <= p.x || y+c.body.h <= p.y) continue;
        // 0x45b570 rejects non-player contacts and disables the picked item;
        // 0x410980 increments the placed-bonus count and adds its unsigned INI score.
        c.collected = true;
        if (c.star_bit) stars |= c.star_bit;
        else if (!c.loose) ++coins;
        score += c.score;
    }
}

void draw_collectibles(Image& target, Rect view, const LevelCollectibles& level, const CollectibleSpriteLookup& lookup,
                       std::uint64_t elapsed_ticks) {
    if (target.w != view.w || target.h != view.h) throw std::runtime_error("collectible viewport mismatch");
    std::map<std::string_view, std::reference_wrapper<const Image>> strips;
    for (const auto& c : level.items) {
        if (c.collected) continue;
        const auto left = std::llround(c.x) + c.offset_x - view.x;
        const auto top = std::llround(c.y) + c.offset_y - view.y;
        if (left >= view.w || top >= view.h) continue;
        auto it = strips.find(c.sprite);
        if (it == strips.end()) it = strips.emplace(c.sprite,lookup(c.sprite)).first;
        const Image& strip = it->second.get();
        if (c.frames<=0 || c.duration_ticks<=0 || strip.h%c.frames)
            throw std::runtime_error("invalid collectible strip or timing");
        if (left+strip.w<=0 || top+strip.h/c.frames<=0) continue;
        // 0x40e8b3 / 0x40e8d5 truncate the phase increment before the per-tick add at 0x40154b.
        auto span = std::uint64_t(c.frames)*1024;
        auto step = span/c.duration_ticks;
        int frame = int(((elapsed_ticks%span)*step%span)/1024);
        draw_player_frame(target,view,{c.x,c.y},strip,c.frames,frame,c.offset_x,c.offset_y,false);
    }
}
}
