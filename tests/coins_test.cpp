#include "coins.hpp"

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
        "bbx=-1\nbby=-1\nbbxs=2\nbbys=2\nscore=50\n";
    const Bytes config(ini.begin(), ini.end());
    Map m{};
    m.definitions.push_back({0,0,1103});
    Bytes data;
    for (unsigned kind : {0, 13, 0, 1}) {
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
    auto coins = read_coins(data,m,config);
    check(coins.size()==3 && coins[0].instance==2 && coins[1].instance==3 && coins[2].instance==0, "layer order or subtype");
    check(coin_sprite_keys(coins)==std::vector<std::string>{"test/strip","test/other"}, "unique INI art keys");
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
    draw_coins(out,{2,1,1,1},coins,strip,1);
    check(small_loads==1 && big_loads==1 && out.pixels[0].r==7, "borrow each distinct strip once");
    draw_coins(out,{2,1,1,1},coins,strip,3);
    check(out.pixels[0].r==19 && out.pixels[0].a==255, "fixed-point phase or frame crop");
    draw_coins(out,{2,1,1,1},coins,strip,4);
    check(out.pixels[0].r==7, "animation did not wrap");
    check(collect_coins(coins,{-8,0,9,1}).count==0, "touching boundary counted as overlap");
    check(collect_coins(coins,{2,0,0,1}).count==0, "empty body collected a coin");
    auto hit=collect_coins(coins,{0,0,2,1});
    check(hit.count==3 && hit.score==84 && collect_coins(coins,{0,0,2,1}).score==0, "award exactly once");
    Image after(1,1);
    draw_coins(after,{2,1,1,1},coins,strip);
    check(small_loads==3 && big_loads==3 && after.pixels[0].a==0, "collected art was drawn");

    auto broken=m;
    --broken.instances[2].end;
    rejects([&]{ read_coins(data,broken,config); }, "truncated property accepted");
    data[data.size()-2]=3;
    rejects([&]{ read_coins(data,m,config); }, "repeated layer member accepted");
}

Bytes read(const std::filesystem::path& path) {
    std::ifstream f(path,std::ios::binary);
    if (!f) throw std::runtime_error("cannot read "+path.string());
    return {std::istreambuf_iterator<char>(f),{}};
}

void installed(const std::filesystem::path& data) {
    auto bytes=read(data/"maps"/"map1-1.map");
    auto m=read_map(bytes);
    auto coins=read_coins(bytes,m,read(data/"objects"/"bonus"/"bonus.ini"));
    std::vector<std::string> keys{"objects/bonus/coin_small","objects/bonus/coin_big"};
    check(coin_sprite_keys(coins)==keys && coins.size()==177, "level-one coin inventory");
    unsigned small=0,big=0;
    for (const auto& c: coins) {
        bool s=c.sprite==keys[0];
        (s ? small : big)++;
        check(c.frames==10 && c.duration_ticks==100 && c.score==(s?10u:50u) && c.offset_x==(s?-32:-44) && c.offset_x==c.offset_y &&
              c.body.x==(s?-22:-31) && c.body.y==c.body.x && c.body.w==-2*c.body.x && c.body.h==c.body.w,
              "level-one art or score configuration");
    }
    check(small==148 && big==29, "level-one subtype counts");
    auto at=[&](unsigned index,int x,int y,const std::string& key) {
        return std::any_of(coins.begin(),coins.end(),[&](const Coin& c) {
            return c.instance==index && c.x==x && c.y==y && c.sprite==key;
        });
    };
    check(at(604,-5253,-192,keys[0]) && at(605,-4972,-92,keys[1]), "level-one anchors");
    const auto& first=coins.front();
    Rect sample{int(first.x)+first.offset_x,int(first.y)+first.offset_y,1,1};
    Image out(1,1), numbered(1,10);
    for (unsigned i=0;i<10;++i) numbered.pixels[i]={std::uint8_t(i),0,0,255};
    auto frame_at=[&](unsigned tick) {
        draw_coins(out,sample,coins,[&](const std::string&) -> const Image& { return numbered; },tick);
        return out.pixels[0].r;
    };
    check(frame_at(10)==0 && frame_at(11)==1 && frame_at(100)==9 && frame_at(101)==0,
          "shipped coin clock differs from the Windows fixed-point boundaries");
    auto a=collect_coins(coins,{-5253,-192,1,1}), b=collect_coins(coins,{-4972,-92,1,1});
    check(a.count==1 && a.score==10 && b.count==1 && b.score==50, "level-one independent pickups");
    auto rest=collect_coins(coins,{-20000,-20000,40000,40000});
    check(rest.count==175 && rest.score==2870, "remaining placed bonuses");
    std::cout<<"map1-1: 148 small + 29 big = 2930 points\n";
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
