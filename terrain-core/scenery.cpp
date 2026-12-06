#include "scenery.hpp"

#include <cmath>
#include <stdexcept>

namespace ag {
Scenery split_scenery(std::vector<SceneryLayer> layers, const std::string& actor_layer) {
    Scenery result;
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
            groups->push_back({layer.scroll_x,layer.scroll_y,{},{},{}});
        auto& quads=groups->back().quads;
        quads.insert(quads.end(),std::make_move_iterator(layer.quads.begin()),std::make_move_iterator(layer.quads.end()));
    }
    if (!found) throw std::runtime_error("missing actor layer: "+actor_layer);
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

void draw_scenery(Image& target, Rect camera, std::vector<SceneryGroup>& groups, const LoadSprite& load) {
    if (target.w!=camera.w || target.h!=camera.h) throw std::runtime_error("scenery viewport mismatch");
    constexpr int margin=64;
    for (auto& g : groups) {
        auto v=layer_view(g.scroll_x,g.scroll_y,camera);
        auto& a=g.cached;
        if (!g.image || v.x<a.x || v.y<a.y || std::int64_t(v.x)+v.w>std::int64_t(a.x)+a.w ||
            std::int64_t(v.y)+v.h>std::int64_t(a.y)+a.h) {
            a={v.x-margin,v.y-margin,v.w+2*margin,v.h+2*margin};
            g.image=render(g.quads,a,load);
        }
        composite(target,*g.image,v.x-a.x,v.y-a.y);
    }
}
}
