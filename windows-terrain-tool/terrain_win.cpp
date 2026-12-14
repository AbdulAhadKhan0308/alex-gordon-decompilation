#define NOMINMAX
#include <windows.h>
#include <objidl.h>
#include <gdiplus.h>
#include "player.hpp"
#include "scenery.hpp"
#include "game.hpp"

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

Image decode_image(const fs::path& file) {
    gd::Bitmap bmp(file.c_str());
    check(bmp.GetLastStatus(),"decoding "+file.string());
    Image img(static_cast<int>(bmp.GetWidth()),static_cast<int>(bmp.GetHeight()));
    gd::Rect rect(0,0,img.w,img.h);
    gd::BitmapData bits{};
    check(bmp.LockBits(&rect,gd::ImageLockModeRead,PixelFormat32bppARGB,&bits),"reading "+file.string());
    for (int y=0; y<img.h; ++y) {
        auto row=static_cast<const BYTE*>(bits.Scan0)+std::ptrdiff_t(y)*bits.Stride;
        for (int x=0; x<img.w; ++x) img.pixels[std::size_t(y)*img.w+x]={row[4*x+2],row[4*x+1],row[4*x],row[4*x+3]};
    }
    check(bmp.UnlockBits(&bits),"unlocking "+file.string());
    return img;
}

Image sprite(const fs::path& data, const std::string& key, bool mask_required=false) {
    fs::path stem = data / fs::path(key);
    fs::path jpg = stem, gif = stem;
    jpg += ".jpg";
    gif += ".gif";
    auto mask=stem.parent_path()/("_"+stem.filename().string()+".tga");
    if (fs::exists(jpg)) {
        auto img=decode_image(jpg);
        for (auto& p : img.pixels) p.a=255;
        if (mask_required || fs::exists(mask)) apply_mask(img,read(mask));
        return img;
    }
    if (fs::exists(gif)) {
        // Effect sprites (rock chips, dust, rays) are GIFs; a grayscale `_name.gif` holds the alpha.
        auto img=decode_image(gif);
        auto gif_mask=stem.parent_path()/("_"+stem.filename().string()+".gif");
        if (fs::exists(gif_mask)) {
            auto alpha=decode_image(gif_mask);
            if (alpha.w!=img.w || alpha.h!=img.h) throw std::runtime_error("GIF mask size differs: "+gif_mask.string());
            for (std::size_t i=0; i<img.pixels.size(); ++i) img.pixels[i].a=alpha.pixels[i].r;
        }
        return img;
    }
    // A few effects ship as a single TGA, such as the water caustics and the exit door's eyes.
    fs::path tga=stem; tga+=".tga";
    auto img=decode_tga(read(tga));
    if (mask_required || fs::exists(mask)) apply_mask(img,read(mask));
    return img;
}

// Decodes each sprite once and hands out stable references, as LoadSprite requires.
struct SpriteStore {
    fs::path data;
    std::map<std::string,Image> decoded;
    const Image& operator()(const std::string& key) {
        auto it=decoded.find(key);
        if (it==decoded.end()) it=decoded.emplace(key,sprite(data,key)).first;
        return it->second;
    }
};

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
            auto scenery=split_scenery(read_scenery_layers(bytes,map),"player",map.width,map.height);
            Imaging imaging;
            SpriteStore store{argv[2],{}};
            LoadSprite load=std::ref(store);
            Image img(w,h);
            draw_scenery(img,camera,scenery.back,load);
            draw_standing_player(img,camera,player,sprite(argv[2],player.sprite,true));
            draw_scenery(img,camera,scenery.front,load);
            save_png(std::move(img),output);
            std::cout<<scenery.back.size()<<" background and "<<scenery.front.size()<<" foreground scroll groups; "
                     <<store.decoded.size()<<" sprite keys; camera "<<camera.x<<","<<camera.y<<" "<<w<<"x"<<h<<" -> "<<output.string()<<"\n";
            return 0;
        }
        if (argc==4 && std::string(argv[1])=="play") {
            // stdin: "TICKS DIRECTION JUMP" advances; "at X Y" moves Alex; "shot OUT.png" saves the 800x600 camera view.
            fs::path data=argv[2], file=argv[3];
            auto bytes=read(file); auto map=read_map(bytes);
            auto lines=read_wrf(read(fs::path(file).replace_extension(".wrf")));
            auto obj=data/"objects";
            auto game=open_game(bytes,map,std::move(lines),{read(obj/"hero"/"cat.ini"),read(obj/"bonus"/"bonus.ini"),
                read(obj/"checkpoint"/"checkpoint.ini"),read(obj/"turtle"/"turtle.ini"),read(obj/"entrance"/"entrance.ini")});
            Imaging imaging;
            SpriteStore store{data,{}};
            LoadSprite load=std::ref(store);
            if (game.exit.present) use_door_art(game.exit,store(game.exit.door_sprite));
            std::string word;
            while (std::cin>>word) {
                if (word=="at") {
                    float x,y;
                    if (!(std::cin>>x>>y)) throw std::runtime_error("expected: at X Y");
                    respawn_player(game.hero,{x,y});
                    game.camera.snap(camera_target(game.hero));
                } else if (word=="shot") {
                    fs::path out;
                    if (!(std::cin>>out) || out.extension()!=".png") throw std::runtime_error("expected: shot OUT.png");
                    auto view=camera_view(game.camera,game.map_w,game.map_h,800,600);
                    Image img(800,600);
                    draw_game(img,{view.x,view.y,800,600},game,load);
                    save_png(std::move(img),out);
                } else {
                    int ticks, x, y=0, jump, boost=0;
                    if (word=="move") {
                        if (!(std::cin>>ticks>>x>>y>>jump>>boost))
                            throw std::runtime_error("expected: move TICKS X Y JUMP BOOST");
                    } else {
                        ticks=integer(word.c_str());
                        if (!(std::cin>>x>>jump)) throw std::runtime_error("expected: TICKS DIRECTION JUMP");
                    }
                    if (ticks<0 || x<-1 || x>1 || y<-1 || y>1 || jump<0 || jump>1 || boost<0 || boost>1)
                        throw std::runtime_error("invalid tick count, direction or button");
                    for (int i=0;i<ticks;++i) step_game(game,{x,y,i==0 && jump,boost!=0});
                }
                const auto& p=game.hero;
                std::cout<<"tick "<<game.ticks<<" alex "<<p.position.x<<","<<p.position.y<<" hearts "<<game.health
                         <<" lives "<<game.lives<<" money "<<game.loot.score<<" stars "<<game.loot.stars
                         <<" checkpoint "<<game.checkpoints.current<<" grounded "<<p.grounded
                         <<" grip "<<p.grip<<" swimming "<<p.swimming<<" air "<<p.air<<" exit "<<game.exit.state
                         <<" outcome "<<int(game.outcome)<<"\n";
            }
            return 0;
        }
        bool with_player = argc>1 && std::string(argv[1])=="player";
        if ((argc!=5 && argc!=9) || (!with_player && std::string(argv[1])!="render"))
            throw std::runtime_error("usage: terrain inspect MAPS_DIR | terrain trace DATA_DIR MAP_FILE | "
                                     "terrain render|player DATA_DIR MAP_FILE OUT.png [left top width height] | "
                                     "terrain scene DATA_DIR MAP_FILE OUT.png center_x center_y [width height] | "
                                     "terrain play DATA_DIR MAP_FILE < commands");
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
        SpriteStore store{argv[2],{}};
        auto img=render(tiles,view,std::ref(store));
        if (player) {
            auto strip=sprite(argv[2],player->sprite,true);
            draw_standing_player(img,view,*player,strip);
            std::cout<<"Player: spawn=("<<player->spawn.x<<","<<player->spawn.y<<"), rest=("
                     <<player->rest.x<<","<<player->rest.y<<"), WRF segment "<<player->floor_index<<"\n";
        }
        save_png(std::move(img),output);
        std::cout<<tiles.size()<<" terrain instances; "<<store.decoded.size()<<" visible sprite keys; viewport "
                 <<view.x<<","<<view.y<<" "<<view.w<<"x"<<view.h<<" -> "<<output.string()<<"\n";
    } catch (const std::exception& e) {
        std::cerr<<"terrain: "<<e.what()<<"\n"; return 1;
    }
}
