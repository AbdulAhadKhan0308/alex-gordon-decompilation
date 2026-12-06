#pragma once

#include "terrain.hpp"

#include <optional>

namespace ag {
struct SceneryLayer {
    std::string name;
    float scroll_x{1}, scroll_y{1};  // MAP layer properties 49 and 50.
    bool flag46{};                   // Set on the four layers with factor-0 X; Game.exe ignores it.
    std::vector<Tile> quads;         // Sprite quads in layer-member order.
};
// Every MAP layer, in draw order.
std::vector<SceneryLayer> read_scenery_layers(const Bytes& bytes, const Map& map);

struct SceneryGroup {
    float scroll_x, scroll_y;
    std::vector<Tile> quads;
    Rect cached{};
    std::optional<Image> image;
};
// Consecutive layers sharing scroll factors, split around the named actor layer.
struct Scenery { std::vector<SceneryGroup> back, front; };
Scenery split_scenery(std::vector<SceneryLayer> layers, const std::string& actor_layer);

// The original keeps the camera centered: screen = world - camera_center * factor + half the view.
Rect layer_view(float scroll_x, float scroll_y, Rect camera);
void draw_scenery(Image& target, Rect camera, std::vector<SceneryGroup>& groups, const LoadSprite& load);
}
