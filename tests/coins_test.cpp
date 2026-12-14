#include "collectibles.hpp"

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <stdexcept>

namespace {
using namespace ag;
void check(bool ok, const char* message) {
    if (!ok) throw std::runtime_error(message);
}
template<class F> void rejects(F run, const char* message) {
    try { run(); } catch (const std::runtime_error&) { return; }
    throw std::runtime_error(message);
}

void synthetic() {
    const std::string ini =
        "[coin_small]\r\nname=DATA\\Test\\Strip.tga \r\nframes=2\ntime=30\nsprx=-1\nspry=0\n"
        "bbx=-1\nbby=-1\nbbxs=2\nbbys=2\nscore=17\n[other]\nignored\n"
        "[coin_big]\nname=DATA\\Test\\Other.tga\nframes=1\ntime=40\nsprx=-1\nspry=0\n"
        "bbx=-1\nbby=-1\nbbxs=2\nbbys=2\nscore=50\n"
        "[life]\nname=DATA\\Test\\Life.tga\nframes=1\ntime=40\nsprx=0\nspry=0\n"
        "bbx=0\nbby=0\nbbxs=1\nbbys=1\nscore=0\n"
        "[armor]\nname=DATA\\Test\\Heart.tga\nframes=1\ntime=40\nsprx=0\nspry=0\n"
        "bbx=0\nbby=0\nbbxs=1\nbbys=1\nscore=0\n"
        "[lucky_star]\nname=DATA\\Test\\Star.tga\nframes=1\ntime=100\nsprx=0\nspry=0\n"
        "bbx=0\nbby=0\nbbxs=2\nbbys=2\nscore=0\n";
    const Bytes config(ini.begin(), ini.end());
    Map m{};
    m.definitions.push_back({0,0,1103});
    Bytes data;
    for (unsigned kind : {0, 99, 0, 1}) {
        auto start = data.size();
        data.resize(start+30);
        // (39,40) = (2,1); the 75 byte, not the definition index, selects the pickup.
        data.insert(data.end(), {40,0,8,0,0,128,63, 39,0,8,0,0,0,64, 51,0,9,'c','o','i','n','s',0,
                                 75,0,6,std::uint8_t(kind), 157,0,5,0,0});
        m.instances.push_back({start,data.size(),0});
    }
    auto start = data.size();
    data.resize(start+30);
    data.insert(data.end(), {'c','o','i','n','s',0, 4,0, 3,0, 4,0, 2,0, 1,0});
    m.layers.push_back({start,data.size(),0});
    auto level = read_collectibles(data,m,config);
    const auto& coins=level.items;
    check(coins.size()==3 && coins[0].instance==2 && coins[1].instance==3 && coins[2].instance==0, "layer order or subtype");
    check(coins[0].sprite=="test/strip" && coins[1].sprite=="test/other" && level.total_coins==3, "coin art or total");
    check(coins[0].x==2 && coins[0].y==1 && coins[0].score==17, "anchor or INI value");

    int small_loads=0, big_loads=0;
    Image small(2,4), big(2,2);
    small.pixels[1]={7,8,9,255};
    small.pixels[5]={19,51,93,255}; // Frame 1, right pixel of the top row.
    auto strip = [&](const std::string& key) -> const Image& {
        if (key=="test/strip") { ++small_loads; return small; }
        check(key=="test/other","unexpected sprite request");
        ++big_loads;
        return big;
    };
    Image out(1,1);
    draw_collectibles(out,{2,1,1,1},level,strip,1);
    check(small_loads==1 && big_loads==1 && out.pixels[0].r==7, "borrow each distinct strip once");
    draw_collectibles(out,{2,1,1,1},level,strip,3);
    check(out.pixels[0].r==19 && out.pixels[0].a==255, "fixed-point phase or frame crop");
    draw_collectibles(out,{2,1,1,1},level,strip,4);
    check(out.pixels[0].r==7, "animation did not wrap");
    level.collect({-8,0,9,1});
    level.collect({2,0,0,1});
    check(level.coins==0, "empty or touching body collected a coin");
    level.collect({0,0,2,1});
    level.collect({0,0,2,1});
    check(level.coins==3 && level.score==84 && !level.stars, "award exactly once");
    Image after(1,1);
    draw_collectibles(after,{2,1,1,1},level,strip);
    check(small_loads==3 && big_loads==3 && after.pixels[0].a==0, "collected art was drawn");

    // Replace the unknown pickup with a star. The final two fields are subtype 75 and slot 157.
    auto starData=data;
    auto star=[&](unsigned instance,unsigned slot) {
        auto end=m.instances.at(instance).end;
        starData[end-6]=18; starData[end-2]=std::uint8_t(slot);
    };
    star(1,2);
    auto withStar=read_collectibles(starData,m,config);
    check(withStar.total_coins==3 && withStar.star_slots==4 && withStar.stars==0,"wrong initial star inventory");
    withStar.collect({3,2,1,1});
    withStar.collect({3,2,1,1});
    check(withStar.stars==4 && withStar.coins==0 && withStar.score==0,"star should set its own slot, once");
    star(0,2);
    rejects([&]{ read_collectibles(starData,m,config); }, "duplicate star slot accepted");
    star(0,3);
    rejects([&]{ read_collectibles(starData,m,config); }, "out-of-range level star slot accepted");

    auto broken=m;
    --broken.instances[2].end;
    rejects([&]{ read_collectibles(data,broken,config); }, "truncated property accepted");
    data[data.size()-2]=3;
    rejects([&]{ read_collectibles(data,m,config); }, "repeated layer member accepted");
}

Bytes read(const std::filesystem::path& path) {
    std::ifstream f(path,std::ios::binary);
    if (!f) throw std::runtime_error("cannot read "+path.string());
    return {std::istreambuf_iterator<char>(f),{}};
}

void installed(const std::filesystem::path& data) {
    auto bytes=read(data/"maps"/"map1-1.map");
    auto m=read_map(bytes);
    auto level=read_collectibles(bytes,m,read(data/"objects"/"bonus"/"bonus.ini"));
    const auto& coins=level.items;
    std::vector<std::string> keys{"objects/bonus/coin_small","objects/bonus/coin_big"};
    check(coins.size()==181 && level.total_coins==177 && level.star_slots==7 && !level.stars, "level-one collectible inventory");
    unsigned small=0,big=0;
    for (const auto& c: coins) {
        if (c.kind==Collectible::heart) continue;
        if (c.star_bit) {
            check(c.sprite=="objects/bonus/superstar" && c.score==0 && c.body.w==88 && c.body.h==88,
                  "level star must use the lucky_star descriptor, not a score bonus");
            continue;
        }
        bool s=c.sprite==keys[0];
        (s ? small : big)++;
        check(c.frames==10 && c.duration_ticks==100 && c.score==(s?10u:50u) && c.offset_x==(s?-32:-44) && c.offset_x==c.offset_y &&
              c.body.x==(s?-22:-31) && c.body.y==c.body.x && c.body.w==-2*c.body.x && c.body.h==c.body.w,
              "level-one art or score configuration");
    }
    check(small==148 && big==29, "level-one subtype counts");
    auto at=[&](unsigned index,int x,int y,const std::string& key) {
        return std::any_of(coins.begin(),coins.end(),[&](const Collectible& c) {
            return c.instance==index && c.x==x && c.y==y && c.sprite==key;
        });
    };
    check(at(604,-5253,-192,keys[0]) && at(605,-4972,-92,keys[1]), "level-one anchors");
    const auto& first=coins.front();
    Rect sample{int(first.x)+first.offset_x,int(first.y)+first.offset_y,1,1};
    Image out(1,1), numbered(1,10);
    for (unsigned i=0;i<10;++i) numbered.pixels[i]={std::uint8_t(i),0,0,255};
    auto frame_at=[&](unsigned tick) {
        draw_collectibles(out,sample,level,[&](const std::string&) -> const Image& { return numbered; },tick);
        return out.pixels[0].r;
    };
    check(frame_at(10)==0 && frame_at(11)==1 && frame_at(100)==9 && frame_at(101)==0,
          "shipped coin clock differs from the Windows fixed-point boundaries");
    level.collect({-5253,-192,1,1});
    check(level.coins==1 && level.score==10, "small coin tally");
    level.collect({-4972,-92,1,1});
    check(level.coins==2 && level.score==60, "big coin must count once, not fifty times");
    level.collect({-543,-613,1,1});
    level.collect({-543,-613,1,1});
    check(level.stars==2 && level.score==60 && level.coins==2, "slot 1 star affected coin or score counter");
    level.collect({4102,-612,1,1});
    check(level.stars==6, "out-of-order stars must fill their own slots");
    check(level.collect({1420,4,1,1}).hearts==1 && !level.collect({1420,4,1,1}).hearts,
          "the placed heart must restore health once, not count as a coin");
    level.collect({-20000,-20000,40000,40000});
    check(level.coins==177 && level.score==2930 && level.stars==7, "remaining placed collectibles");
    std::cout<<"map1-1: 177 coins, 2930 points, 3 independent level stars\n";
}
}

int main(int argc,char** argv) {
    try {
        synthetic();
        if (argc==2) installed(argv[1]);
        else if (argc!=1) throw std::runtime_error("usage: coins_test [GAME_DATA_DIRECTORY]");
        std::cout<<"Coin checks passed\n";
    } catch (const std::exception& e) {
        std::cerr<<e.what()<<'\n';
        return 1;
    }
}
