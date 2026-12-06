#define NOMINMAX
#include <windows.h>
#include <objidl.h>
#include <gdiplus.h>
#include "player.hpp"
#include "scenery.hpp"

#include <algorithm>
#include <charconv>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iomanip>
#include <map>
#include <optional>
#include <set>
#include <stdexcept>

namespace fs = std::filesystem;
namespace gd = Gdiplus;
using namespace ag;

namespace {
Bytes read(const fs::path& path) {
    std::ifstream f(path,std::ios::binary | std::ios::ate);
    if (!f) throw std::runtime_error("cannot open " + path.string());
    auto size=f.tellg();
    if (size < 0 || size > 64*1024*1024) throw std::runtime_error("invalid input size: " + path.string());
    Bytes b(static_cast<std::size_t>(size));
    f.seekg(0);
    if (!f.read(reinterpret_cast<char*>(b.data()),size)) throw std::runtime_error("could not read " + path.string());
    return b;
}

void check(gd::Status s, const std::string& what) {
    if (s!=gd::Ok) throw std::runtime_error(what + " (GDI+ status " + std::to_string(s) + ")");
}
struct Imaging {
    ULONG_PTR token{};
    Imaging() {
        gd::GdiplusStartupInput options;
        check(gd::GdiplusStartup(&token,&options,nullptr),"starting GDI+");
    }
    ~Imaging() { gd::GdiplusShutdown(token); }
};

Image sprite(const fs::path& data, const std::string& key, bool mask_required=false) {
    fs::path stem = data / fs::path(key);
    fs::path jpg = stem; jpg += ".jpg";
    gd::Bitmap bmp(jpg.c_str());
    check(bmp.GetLastStatus(),"decoding "+jpg.string());
    Image img(static_cast<int>(bmp.GetWidth()),static_cast<int>(bmp.GetHeight()));
    gd::Rect rect(0,0,img.w,img.h);
    gd::BitmapData bits{};
    check(bmp.LockBits(&rect,gd::ImageLockModeRead,PixelFormat32bppARGB,&bits),"reading "+jpg.string());
    for (int y=0; y<img.h; ++y) {
        auto row=static_cast<const BYTE*>(bits.Scan0)+std::ptrdiff_t(y)*bits.Stride;
        for (int x=0; x<img.w; ++x) img.pixels[std::size_t(y)*img.w+x]={row[4*x+2],row[4*x+1],row[4*x],255};
    }
    check(bmp.UnlockBits(&bits),"unlocking "+jpg.string());
    auto mask=stem.parent_path()/("_"+stem.filename().string()+".tga");
    if (mask_required || fs::exists(mask)) apply_mask(img,read(mask));
    return img;
}

void save_png(Image img, const fs::path& path) {
    static_assert(sizeof(Pixel)==4);
    for (auto& p : img.pixels) std::swap(p.r,p.b);
    gd::Bitmap bmp(img.w,img.h,img.w*4,PixelFormat32bppARGB,reinterpret_cast<BYTE*>(img.pixels.data()));
    check(bmp.GetLastStatus(),"creating output bitmap");
    UINT count{}, size{};
    check(gd::GetImageEncodersSize(&count,&size),"finding image encoders");
    std::vector<gd::ImageCodecInfo> codecs((size+sizeof(gd::ImageCodecInfo)-1)/sizeof(gd::ImageCodecInfo));
    check(gd::GetImageEncoders(count,size,codecs.data()),"reading image encoders");
    for (unsigned i=0; i<count; ++i) if (std::wstring(codecs[i].MimeType)==L"image/png") {
        check(bmp.Save(path.c_str(),&codecs[i].Clsid,nullptr),"saving "+path.string());
        return;
    }
    throw std::runtime_error("PNG encoder not installed");
}

int integer(const char* arg) {
    std::string s(arg);
    int v;
    auto res=std::from_chars(s.data(),s.data()+s.size(),v);
    if (res.ec!=std::errc() || res.ptr!=s.data()+s.size()) throw std::runtime_error("invalid integer: "+s);
    return v;
}
void inspect(const fs::path& dir) {
    std::set<fs::path> maps;
    for (const auto& f : fs::directory_iterator(dir)) if (f.path().extension()==".map") maps.insert(f.path());
    if (maps.empty()) throw std::runtime_error("no maps in "+dir.string());
    for (auto file : maps) {
        auto name=file.filename().string();
        auto m=read_map(read(file));
        auto segments=read_wrf(read(file.replace_extension(".wrf")));
        std::cout<<name<<": "<<m.width<<"x"<<m.height<<", "<<m.definitions.size()<<" definitions, "
                 <<m.instances.size()<<" instances, "<<m.layers.size()<<" layers, "<<segments.size()<<" segments\n";
    }
}
}

int main(int argc, char** argv) {
    try {
        if (argc==3 && std::string(argv[1])=="inspect") { inspect(argv[2]); return 0; }
        if (argc==4 && std::string(argv[1])=="trace") {
            auto bytes=read(argv[3]); auto map=read_map(bytes);
            fs::path wrf=argv[3];
            auto lines=read_wrf(read(wrf.replace_extension(".wrf")));
            auto ini=read(fs::path(argv[2])/"objects"/"hero"/"cat.ini");
            auto p=platform_player(standing_player(read_player_spawn(bytes,map),lines,ini),ini);
            std::cout<<std::setprecision(9);
            int direction,jump;
            while (std::cin>>direction) {
                if (!(std::cin>>jump) || (jump!=0 && jump!=1)) throw std::runtime_error("expected direction and jump (0/1)");
                step_player(p,lines,direction,jump!=0);
                std::cout<<p.position.x<<" "<<p.position.y<<" "<<p.velocity.x<<" "<<p.velocity.y
                         <<" "<<p.grounded<<" "<<int(p.action)<<" "<<p.phase/1024<<" "<<p.face_left<<"\n";
            }
            if (!std::cin.eof()) throw std::runtime_error("invalid trace input");
            return 0;
        }
        if ((argc==7 || argc==9) && std::string(argv[1])=="scene") {
            fs::path output=argv[4];
            if (output.extension()!=".png") throw std::runtime_error("output must be a .png file");
            auto bytes=read(argv[3]); auto map=read_map(bytes);
            fs::path wrf=argv[3];
            auto player=standing_player(read_player_spawn(bytes,map),read_wrf(read(wrf.replace_extension(".wrf"))),
                                        read(fs::path(argv[2])/"objects"/"hero"/"cat.ini"));
            int w=argc==9 ? integer(argv[7]) : 800, h=argc==9 ? integer(argv[8]) : 600;
            Rect camera{integer(argv[5])-w/2,integer(argv[6])-h/2,w,h};
            auto scenery=split_scenery(read_scenery_layers(bytes,map),"player");
            Imaging imaging;
            std::map<std::string,Image> decoded;
            auto load=[&](const std::string& key) {
                auto it=decoded.find(key);
                if (it==decoded.end()) it=decoded.emplace(key,sprite(argv[2],key)).first;
                return it->second;
            };
            Image img(w,h);
            draw_scenery(img,camera,scenery.back,load);
            draw_standing_player(img,camera,player,sprite(argv[2],player.sprite,true));
            draw_scenery(img,camera,scenery.front,load);
            save_png(std::move(img),output);
            std::cout<<scenery.back.size()<<" background and "<<scenery.front.size()<<" foreground scroll groups; "
                     <<decoded.size()<<" sprite keys; camera "<<camera.x<<","<<camera.y<<" "<<w<<"x"<<h<<" -> "<<output.string()<<"\n";
            return 0;
        }
        bool with_player = argc>1 && std::string(argv[1])=="player";
        if ((argc!=5 && argc!=9) || (!with_player && std::string(argv[1])!="render"))
            throw std::runtime_error("usage: terrain inspect MAPS_DIR | terrain trace DATA_DIR MAP_FILE | "
                                     "terrain render|player DATA_DIR MAP_FILE OUT.png [left top width height] | "
                                     "terrain scene DATA_DIR MAP_FILE OUT.png center_x center_y [width height]");
        fs::path output=argv[4];
        if (output.extension()!=".png") throw std::runtime_error("output must be a .png file");
        auto bytes=read(argv[3]);
        auto map=read_map(bytes);
        auto tiles=read_terrain(bytes,map);
        std::optional<StandingPlayer> player;
        if (with_player) {
            fs::path wrf=argv[3];
            player=standing_player(read_player_spawn(bytes,map),read_wrf(read(wrf.replace_extension(".wrf"))),
                                   read(fs::path(argv[2])/"objects"/"hero"/"cat.ini"));
        }
        auto view=argc==5 ? bounds(tiles) : Rect{integer(argv[5]),integer(argv[6]),integer(argv[7]),integer(argv[8])};
        Imaging imaging;
        std::set<std::string> loaded;
        auto img=render(tiles,view,[&](const std::string& key) {
            loaded.insert(key); return sprite(argv[2],key);
        });
        if (player) {
            auto strip=sprite(argv[2],player->sprite,true);
            draw_standing_player(img,view,*player,strip);
            std::cout<<"Player: spawn=("<<player->spawn.x<<","<<player->spawn.y<<"), rest=("
                     <<player->rest.x<<","<<player->rest.y<<"), WRF segment "<<player->floor_index<<"\n";
        }
        save_png(std::move(img),output);
        std::cout<<tiles.size()<<" terrain instances; "<<loaded.size()<<" visible sprite keys; viewport "
                 <<view.x<<","<<view.y<<" "<<view.w<<"x"<<view.h<<" -> "<<output.string()<<"\n";
    } catch (const std::exception& e) {
        std::cerr<<"terrain: "<<e.what()<<"\n"; return 1;
    }
}
