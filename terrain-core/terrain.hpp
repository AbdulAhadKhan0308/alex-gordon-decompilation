#pragma once

#include <array>
#include <cstdint>
#include <functional>
#include <string>
#include <vector>

namespace ag {
using Bytes = std::vector<std::uint8_t>;

struct Block { std::size_t payload, end; unsigned tag; };
struct Map {
    int width, height;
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
    bool flip_x{}, flip_y{}, repeat{};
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
Rect bounds(const std::vector<Tile>& tiles);
using LoadSprite = std::function<Image(const std::string& key)>;
Image render(const std::vector<Tile>& tiles, Rect viewport, const LoadSprite& load);
// Alpha-blend the target-sized region of source starting at (source_x, source_y) over target.
void composite(Image& target, const Image& source, int source_x, int source_y);
}
