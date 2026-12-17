#pragma once

#include "terrain.hpp"

#include <cstdint>
#include <functional>
#include <optional>

namespace ag {
// cSkewTile (type 204, Game.exe 0x432e40/0x433170): one edge sways and springs away from the hero.
struct Sway {
    int edge{}, period_x{}, period_y{};                        // MAP 79, 80, 81 (ms)
    float amp_x{}, amp_y{}, max_x{}, max_y{};                  // 82, 83, 84, 85
    float couple{}, push{}, spring{}, rate{}, damp{};          // 86, 87, 88, 89, 90
    float sx{}, sy{}, vx{}, vy{};                              // spring state
};
// cWaterPlane/Mirror/Border (201-203, mesh 0x435fe0): inner or all vertices bob +-8 px with a 4 s period.
struct Wave {
    int cols{}, rows{};
    std::vector<int> phase;                                    // per vertex, ms; -1 keeps the vertex still
    float near_factor{1};                                      // 201: bottom edge scroll factor (MAP 72)
    bool scroll{};                                             // texture follows the camera horizontally
};
// cWaterCaustic (1127, 0x435a20): a circling texture window, blended as 2 x src x dst.
struct Caustic { int period{}, radius{}; float scale_u{}, scale_v{}; };
struct Stream {
    std::string texture;
    float scale_u{}, scale_v{};
    int period{}, strength{};
};

struct SceneryQuad {
    Tile tile;
    unsigned type{200};
    std::int64_t time{};                                       // ms, including any start phase
    Sway sway;
    float drift_x{}, drift_y{};                                // 213: units per 10 ms tick (MAP 124/125 / 100)
    Wave wave;
    Caustic caustic;
    Stream stream;
    int glow_period{}, glow_min{};
    // Additive light needs the actual backdrop, not a transparent static-layer cache.
    bool animated() const { return type!=200 || tile.light; }
};

struct SceneryLayer {
    std::string name;
    float scroll_x{1}, scroll_y{1};  // MAP layer properties 49 and 50.
    bool flag46{};                   // Set on the four layers with factor-0 X; Game.exe ignores it.
    std::vector<SceneryQuad> quads;  // Sprite quads in layer-member order.
};
// Every MAP layer, in draw order. Random phases use the game's LCG with a fixed seed.
std::vector<SceneryLayer> read_scenery_layers(const Bytes& bytes, const Map& map);

// A run of consecutive quads: static ones are cached when large, animated ones are drawn every frame.
struct ScenerySegment {
    std::vector<Tile> tiles;
    std::vector<SceneryQuad> animated;
    bool cache{};
    Rect cached{};
    std::optional<Image> image;
    // Per cached row, the first and one-past-last non-transparent column, so compositing skips empty pixels.
    std::vector<std::pair<int,int>> spans;
};
struct SceneryGroup {
    float scroll_x, scroll_y;
    std::vector<std::string> layers;
    std::vector<ScenerySegment> segments;
    std::optional<Rect> backdrop{};
};
// Consecutive layers sharing scroll factors, split around the named actor layer.
struct Scenery {
    std::vector<SceneryGroup> back, front;
    int map_w{}, map_h{};
};
Scenery split_scenery(std::vector<SceneryLayer> layers, const std::string& actor_layer, int map_w=0, int map_h=0);

// The original keeps the camera centered: screen = world - camera_center * factor + half the view.
Rect layer_view(float scroll_x, float scroll_y, Rect camera);

struct HeroContact { bool present{}; Rect box{}; float vx{}, vy{}; };
// Advances every animated quad by one 10 ms tick.
void step_scenery(Scenery& scenery, const HeroContact& hero);
// Draws placed actors kept in a scenery slot (1105 exit door, 1106 flagstick, 1110 press) in layer space.
using SceneryActor = std::function<void(Image& target, Rect layer_view, const SceneryQuad& quad)>;
// `after` runs once each group has been drawn, for actors that belong to one of its layers.
// Without `actor`, door and flagstick quads draw as plain sprites.
void draw_scenery(Image& target, Rect camera, std::vector<SceneryGroup>& groups, const LoadSprite& load,
                  const std::function<void(const SceneryGroup&)>& after={}, const SceneryActor& actor={});
}
