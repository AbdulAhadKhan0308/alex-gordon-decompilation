#include "terrain.hpp"
#include <iostream>
#include <stdexcept>

using namespace ag;
namespace {
void check(bool condition) { if (!condition) throw std::runtime_error("terrain test failed"); }
template<class F> void rejects(F f) {
    try { f(); } catch (const std::runtime_error&) { return; }
    throw std::runtime_error("malformed input accepted");
}
}
int main() {
    Bytes map{'M','A','P','_','V','3','.','0',4};
    map.resize(209);
    map.insert(map.end(), {1,0, 6,0,0,0,200,0, 1,0,0,0, 6,0,0,0,0,0, 0,0});
    check(read_map(map).instances.at(0).payload==227);
    auto bad=map; bad[225]=1;
    rejects([&]{ read_map(bad); });
    bad=map; bad[211]=255;
    rejects([&]{ read_map(bad); });
    map.push_back(0);
    rejects([&]{ read_map(map); });
    rejects([]{ read_wrf({3,255,255,255,255}); });

    Image color(2,2);
    for (auto& p : color.pixels) p={120,80,40,255};
    Bytes mask(18);
    mask[2]=3; mask[12]=2; mask[14]=2; mask[16]=8;
    mask.insert(mask.end(),{127,255,0,65});
    apply_mask(color,mask);
    check(color.pixels[0].a==0 && color.pixels[1].a==65 && color.pixels[2].a==127);
    Tile tile{};
    tile.x=-9; tile.y=5; tile.ox=-1; tile.oy=-1; tile.width=2; tile.height=2; tile.flip_x=true;
    tile.diffuse.fill({255,255,255,255});
    auto adjacent=tile; adjacent.x+=2;
    auto view=bounds({tile,adjacent});
    check(view.x==-10 && view.y==4 && view.w==4 && view.h==2);
    auto out=render({tile,adjacent},view,[&](const std::string&){ return color; });
    check(out.pixels[0].a==65 && out.pixels[1].a==0 && out.pixels[2].a==65 &&
          out.pixels[4].a==255 && out.pixels[5].a==127 && out.pixels[0].r==120);
    mask.pop_back();
    rejects([&]{ apply_mask(color,mask); });
    std::cout<<"MAP bounds, WRF count, TGA orientation, mirrored placement and alpha passed\n";
}
