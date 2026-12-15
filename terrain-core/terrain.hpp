#pragma once

#include <array>
#include <cstdint>
#include <functional>
#include <string>
#include <vector>

namespace ag {
using Bytes = std::vector<std::uint8_t>;
using LoadData = std::function<Bytes(const std::string& relative_path)>;

struct Block { std::size_t payload, end; unsigned tag; };
struct Map {
    int width, height;
    unsigned environment{}, time_limit{};
    bool collect_all{};
    unsigned first_count, second_count;
    std::vector<Block> definitions, instances, layers;
};
struct Segment { float x1, y1, x2, y2, length; unsigned tag; };
Map read_map(const Bytes& data);
std::vector<Segment> read_wrf(const Bytes& data);
std::string sprite_key(std::string logical_path);

struct Pixel { std::uint8_t r{}, g{}, b{}, a{}; };
struct Tile {
    unsigned instance{};
    std::string sprite, layer;
    float x{}, y{}, ox{}, oy{}, width{}, height{}, angle{};
    bool flip_x{}, flip_y{}, repeat{}, light{};
    std::array<Pixel, 4> diffuse{}, additive{};
};
std::vector<Tile> read_terrain(const Bytes& bytes, const Map& map);

struct Rect { int x, y, w, h; };
struct Image {
    int w, h;
    std::vector<Pixel> pixels;
    Image(int width, int height);
};
void apply_mask(Image& color, const Bytes& tga);
// Uncompressed colour-mapped (8-bit index), true-colour (24/32-bit) or grayscale TGA. Grayscale becomes opaque gray.
Image decode_tga(const Bytes& tga);
Rect bounds(const std::vector<Tile>& tiles);
// Returns a reference that stays valid while the caller's sprite store is unchanged.
using LoadSprite = std::function<const Image&(const std::string& key)>;
Image render(const std::vector<Tile>& tiles, Rect viewport, const LoadSprite& load);
void draw_tiles(Image& target, Rect viewport, const std::vector<Tile>& tiles, const LoadSprite& load);
// Draws one quad whose `edge` (0 top, 1 right, 2 bottom, 3 left, after the definition's flips) is
// displaced by `shift` in the sprite's local frame before rotation, as Game.exe's cSkewTile does.
struct Shift { float x{}, y{}; };
void draw_shaped(Image& target, Rect viewport, const Tile& tile, const Image& texture, Shift shift, int edge);
// Alpha-blend the target-sized region of source starting at (source_x, source_y) over target.
void composite(Image& target, const Image& source, int source_x, int source_y);
// Straight-alpha "over" with the original's rounding; inline because every layer composite calls it per pixel.
inline void blend_over(Pixel& dst, Pixel src) {
    if (src.a == 0) return;
    if (dst.a == 0 || src.a == 255) { dst = src; return; }
    unsigned s = src.a*255u, d = dst.a*(255u-src.a), a = s+d;
    auto blend = [&](unsigned x, unsigned y) { return std::uint8_t((x*s + y*d + a/2)/a); };
    dst = {blend(src.r,dst.r),blend(src.g,dst.g),blend(src.b,dst.b),std::uint8_t((a+127)/255)};
}
}
