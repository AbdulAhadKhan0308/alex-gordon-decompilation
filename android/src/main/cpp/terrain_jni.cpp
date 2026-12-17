#include "game.hpp"
#include <jni.h>
#include <algorithm>
#include <cmath>
#include <memory>
#include <optional>
#include <set>
#include <stdexcept>
#include <unordered_map>

namespace {
struct Scene {
    std::vector<ag::Tile> tiles;
    std::optional<ag::StandingPlayer> player;
    std::optional<ag::Game> start, game;    // Play mode; a restart copies `start` back
    std::set<std::string> keys;
    std::unordered_map<std::string, ag::Image> textures;
    std::optional<ag::Image> frame;         // reused Play frame, so a frame allocates nothing
    std::uint32_t sounds{};
};

// Preserve pending JVM exceptions (including OOM); never unwind C++ exceptions into Java.
template<class T, class F> T jni(JNIEnv* env, T failure, F body) {
    try { return body(); }
    catch (const std::exception& e) {
        if (!env->ExceptionCheck()) {
            auto cls = env->FindClass("java/io/IOException");
            if (cls) env->ThrowNew(cls, e.what());
        }
        return failure;
    }
}

ag::Bytes bytes(JNIEnv* env, jbyteArray array) {
    if (!array) throw std::runtime_error("missing asset bytes");
    auto n = env->GetArrayLength(array);
    if (n > 16*1024*1024) throw std::runtime_error("asset exceeds 16 MiB");
    ag::Bytes result(n);
    env->GetByteArrayRegion(array, 0, n, reinterpret_cast<jbyte*>(result.data()));
    if (env->ExceptionCheck()) throw std::runtime_error("cannot read asset bytes");
    return result;
}

Scene& scene(jlong handle) {
    if (!handle) throw std::runtime_error("level is closed");
    return *reinterpret_cast<Scene*>(handle);
}

ag::Game& play(jlong handle) {
    auto& g=scene(handle).game;
    if (!g) throw std::runtime_error("this call requires Play mode");
    return *g;
}

jintArray integers(JNIEnv* env, const jint* data, jsize size) {
    auto result = env->NewIntArray(size);
    if (result) env->SetIntArrayRegion(result, 0, size, data);
    return result;
}

std::uint32_t argb(ag::Pixel p) {
    return (std::uint32_t(p.a)<<24)|(std::uint32_t(p.r)<<16)|(std::uint32_t(p.g)<<8)|p.b;
}

jintArray pixels_of(JNIEnv* env, const ag::Image& img) {
    std::vector<jint> out(img.pixels.size());
    std::transform(img.pixels.begin(),img.pixels.end(),out.begin(),[](ag::Pixel p){ return jint(argb(p)); });
    return integers(env,out.data(),static_cast<jsize>(out.size()));
}

std::string key_of(JNIEnv* env, const Scene& s, jstring name) {
    if (!name) throw std::runtime_error("missing sprite key");
    const char* text=env->GetStringUTFChars(name,nullptr);
    if (!text) throw std::runtime_error("cannot read sprite key");
    std::string key(text);
    env->ReleaseStringUTFChars(name,text);
    if (!s.keys.count(key)) throw std::runtime_error("unexpected sprite key");
    return key;
}

void store(Scene& s, const std::string& key, ag::Image image) {
    // The door's dissolve grid depends on its alpha, as when the original loads the level (0x460970).
    if (s.start && s.start->exit.present && key==s.start->exit.door_sprite) {
        ag::use_door_art(s.start->exit,image);
        s.game->exit=s.start->exit;
    }
    s.textures.insert_or_assign(key,std::move(image));
}

// Draws the Play frame for a world viewport into the scene's reused image.
const ag::Image& play_frame(Scene& s, jint x, jint y, jint w, jint h, bool half=false) {
    if (!s.game) throw std::runtime_error("Play frames require Play mode");
    if (w<=0 || h<=0 || w>4096 || h>4096 || jlong(w)*h > 2*1024*1024 ||
        std::abs(jlong(x))>10000000 || std::abs(jlong(y))>10000000)
        throw std::runtime_error("unsupported Play viewport");
    auto texture=[&](const std::string& key) -> const ag::Image& {
        auto it=s.textures.find(key);
        if (it==s.textures.end()) throw std::runtime_error("sprite not loaded: "+key);
        return it->second;
    };
    if (!s.frame || s.frame->w!=w || s.frame->h!=h) s.frame.emplace(w,h);
    else std::fill(s.frame->pixels.begin(),s.frame->pixels.end(),ag::Pixel{});
    s.frame->half_samples=half;
    // Each scroll group caches its own layer-space render; actors are redrawn every frame.
    ag::draw_game(*s.frame,{x,y,w,h},*s.game,texture);
    return *s.frame;
}
}

extern "C" JNIEXPORT jlong JNICALL
Java_org_alexgordon_terrain_NativeLevel_open(JNIEnv* env, jclass, jbyteArray map, jbyteArray wrf, jobject folder,
                                           jboolean playing, jint money, jint lives) {
    return jni<jlong>(env, 0, [&] {
        auto data = bytes(env, map);
        auto s = std::make_unique<Scene>();
        auto index = ag::read_map(data);
        if (!folder) throw std::runtime_error("missing game folder");
        auto cls=env->GetObjectClass(folder);
        if (!cls) return jlong(0);
        auto read=env->GetMethodID(cls,"read","(Ljava/lang/String;Z)[B");
        if (!read) return jlong(0);
        auto load=[&](const std::string& path) {
            auto name=env->NewStringUTF(path.c_str());
            if (!name) throw std::runtime_error("cannot allocate data path");
            auto file=static_cast<jbyteArray>(env->CallObjectMethod(folder,read,name,JNI_FALSE));
            env->DeleteLocalRef(name);
            if (env->ExceptionCheck()) throw std::runtime_error("cannot read "+path);
            auto result=bytes(env,file);
            env->DeleteLocalRef(file);
            return result;
        };
        if (playing) {
            if (money<0 || lives<=0) throw std::runtime_error("invalid starting inventory");
            s->start=ag::open_game(data,index,ag::read_wrf(bytes(env,wrf)),load);
            s->start->loot.score=unsigned(money);
            s->start->lives=lives;
            for (const auto& k : ag::game_sprite_keys(*s->start)) s->keys.insert(k);
            s->game=s->start;
        } else {
            s->tiles = ag::read_terrain(data, index);
            for (const auto& tile : s->tiles) s->keys.insert(tile.sprite);
            if (wrf) {
                s->player=ag::standing_player(ag::read_player_spawn(data,index),ag::read_wrf(bytes(env,wrf)),load("objects/hero/cat.ini"));
                s->keys.insert(s->player->sprite);
            }
        }
        return reinterpret_cast<jlong>(s.release());
    });
}

namespace {
template<class Keys> jobjectArray strings_of(JNIEnv* env, const Keys& keys) {
    auto strings=env->FindClass("java/lang/String");
    if (!strings) return nullptr;
    auto result=env->NewObjectArray(static_cast<jsize>(keys.size()),strings,nullptr);
    if (!result) return nullptr;
    jsize i=0;
    for (const auto& key:keys) {
        auto value=env->NewStringUTF(key.c_str());
        if (!value) return nullptr;
        env->SetObjectArrayElement(result,i++,value);
        env->DeleteLocalRef(value);
        if (env->ExceptionCheck()) return nullptr;
    }
    return result;
}
}

extern "C" JNIEXPORT jobjectArray JNICALL
Java_org_alexgordon_terrain_NativeLevel_soundKeys(JNIEnv* env, jclass) {
    return jni<jobjectArray>(env,nullptr,[&] { return strings_of(env,ag::SoundCues::files); });
}

extern "C" JNIEXPORT jobjectArray JNICALL
Java_org_alexgordon_terrain_NativeLevel_keys(JNIEnv* env, jclass, jlong handle) {
    return jni<jobjectArray>(env,nullptr,[&] { return strings_of(env,scene(handle).keys); });
}

extern "C" JNIEXPORT jintArray JNICALL
Java_org_alexgordon_terrain_NativeLevel_route(JNIEnv* env, jclass, jbyteArray world, jobject target) {
    return jni<jintArray>(env,nullptr,[&] {
        auto route=ag::world_route(bytes(env,world));
        auto type=env->GetObjectClass(target);
        if (!type) return jintArray(nullptr);
        auto add=env->GetMethodID(type,"add","(IIIIZILjava/lang/String;)V");
        if (!add) return jintArray(nullptr);
        for (const auto& stop:route.stops) {
            auto hint=env->NewStringUTF(stop.hint.c_str());
            if (!hint) return jintArray(nullptr);
            env->CallVoidMethod(target,add,stop.area,stop.stage,stop.x,stop.y,stop.bonus,stop.star_cost,hint);
            env->DeleteLocalRef(hint);
            if (env->ExceptionCheck()) return jintArray(nullptr);
        }
        std::vector<jint> dots(route.dots.begin(),route.dots.end());
        return integers(env,dots.data(),jsize(dots.size()));
    });
}

extern "C" JNIEXPORT jintArray JNICALL
Java_org_alexgordon_terrain_NativeLevel_tgaPixels(JNIEnv* env, jclass, jbyteArray packed) {
    return jni<jintArray>(env,nullptr,[&] { return pixels_of(env,ag::decode_tga(bytes(env,packed))); });
}

extern "C" JNIEXPORT jobjectArray JNICALL
Java_org_alexgordon_terrain_NativeLevel_hints(JNIEnv* env, jclass, jlong handle) {
    return jni<jobjectArray>(env,nullptr,[&] {
        std::vector<std::string> keys;
        for (const auto& guide:play(handle).guides) keys.push_back(guide.message);
        return strings_of(env,keys);
    });
}

extern "C" JNIEXPORT jintArray JNICALL
Java_org_alexgordon_terrain_NativeLevel_bonusIcons(JNIEnv* env, jclass, jlong handle) {
    return jni<jintArray>(env,nullptr,[&] {
        const auto& s=scene(handle);
        constexpr int side=32, count=ag::Collectible::ice_boots-ag::Collectible::freeze+1;
        std::vector<jint> icons;
        for (const auto& item:play(handle).loot.items) {
            if (item.kind<ag::Collectible::freeze || item.kind>ag::Collectible::ice_boots) continue;
            const auto& sheet=s.textures.at(item.sprite);
            if (sheet.h%item.frames) throw std::runtime_error("invalid bonus strip: "+item.sprite);
            if (icons.empty()) icons.resize(side*side*count);
            int offset=(item.kind-ag::Collectible::freeze)*side*side;
            for (int y=0;y<side;++y) for (int x=0;x<side;++x) {
                auto pixel=sheet.pixels[std::size_t(y*(sheet.h/item.frames)/side)*sheet.w+x*sheet.w/side];
                icons[offset+y*side+x]=jint(argb(pixel));
            }
        }
        return icons.empty() ? env->NewIntArray(0) : integers(env,icons.data(),jsize(icons.size()));
    });
}

// A shipped map references absent cactus art. Only static foreground decor may be omitted;
// actors, terrain and any other uses of the same key must still be present.
extern "C" JNIEXPORT void JNICALL
Java_org_alexgordon_terrain_NativeLevel_omitDecoration(JNIEnv* env, jclass, jlong handle, jstring name) {
    jni<int>(env,0,[&] {
        auto& g=play(handle);
        auto& s=scene(handle);
        const auto key=key_of(env,s,name);
        for (auto& group:s.start->scenery.front) for (auto& run:group.segments) {
            auto& tiles=run.tiles;
            tiles.erase(std::remove_if(tiles.begin(),tiles.end(),[&](const ag::Tile& t) {
                return t.sprite==key && t.layer=="front" && key.find("/decor/")!=std::string::npos;
            }),tiles.end());
        }
        auto required=ag::game_sprite_keys(*s.start);
        if (std::find(required.begin(),required.end(),key)!=required.end())
            throw std::runtime_error("missing required sprite: "+key);
        g.scenery=s.start->scenery;
        return 1;
    });
}

extern "C" JNIEXPORT void JNICALL
Java_org_alexgordon_terrain_NativeLevel_put(JNIEnv* env, jclass, jlong handle, jstring name,
                                            jint w, jint h, jintArray rgb, jbyteArray mask) {
    jni<int>(env, 0, [&] {
        auto& s = scene(handle);
        if (!rgb || w<=0 || h<=0 || jlong(w)*h > 4*1024*1024 || env->GetArrayLength(rgb)!=jlong(w)*h)
            throw std::runtime_error("invalid sprite dimensions or pixels");
        auto key=key_of(env,s,name);
        ag::Image image(w,h);
        std::vector<jint> row(w);
        for (int y=0; y<h; ++y) {
            env->GetIntArrayRegion(rgb,y*w,w,row.data());
            if (env->ExceptionCheck()) return 0;
            for (int x=0; x<w; ++x) {
                auto p=static_cast<std::uint32_t>(row[x]);
                image.pixels[std::size_t(y)*w+x] = {std::uint8_t(p>>16),std::uint8_t(p>>8),std::uint8_t(p),std::uint8_t(p>>24)};
            }
        }
        if (mask) ag::apply_mask(image,bytes(env,mask));
        store(s,key,std::move(image));
        return 1;
    });
}

// Sprites shipped only as TGA (door eyes, gate sheen, water caustics) are decoded natively.
extern "C" JNIEXPORT void JNICALL
Java_org_alexgordon_terrain_NativeLevel_putTga(JNIEnv* env, jclass, jlong handle, jstring name,
                                               jbyteArray tga, jbyteArray mask) {
    jni<int>(env, 0, [&] {
        auto& s = scene(handle);
        auto key=key_of(env,s,name);
        auto image=ag::decode_tga(bytes(env,tga));
        if (jlong(image.w)*image.h > 4*1024*1024) throw std::runtime_error("TGA sprite too large");
        if (mask) ag::apply_mask(image,bytes(env,mask));
        store(s,key,std::move(image));
        return 1;
    });
}

extern "C" JNIEXPORT jintArray JNICALL
Java_org_alexgordon_terrain_NativeLevel_world(JNIEnv* env, jclass, jlong handle) {
    return jni<jintArray>(env,nullptr,[&] {
        const auto& s=scene(handle);
        const auto r=s.game ? ag::Rect{-s.game->map_w/2,-s.game->map_h/2,s.game->map_w,s.game->map_h} : ag::bounds(s.tiles);
        const jint v[]={r.x,r.y,r.w,r.h};
        return integers(env,v,4);
    });
}

extern "C" JNIEXPORT jfloatArray JNICALL
Java_org_alexgordon_terrain_NativeLevel_anchor(JNIEnv* env, jclass, jlong handle) {
    return jni<jfloatArray>(env,nullptr,[&] {
        const auto& s=scene(handle);
        const auto& player=s.player;
        auto result=env->NewFloatArray((player || s.game) ? 2 : 0);
        if (result && (player || s.game)) {
            const auto xy0=s.game ? s.game->hero.position : player->rest;
            const jfloat xy[]={xy0.x,xy0.y};
            env->SetFloatArrayRegion(result,0,2,xy);
        }
        return result;
    });
}

extern "C" JNIEXPORT jint JNICALL
Java_org_alexgordon_terrain_NativeLevel_step(JNIEnv* env, jclass, jlong handle, jint ticks, jint x, jint y,
                                             jboolean jump, jboolean boost) {
    return jni<jint>(env,0,[&] {
        auto& g=play(handle);
        if (ticks<0 || ticks>12) throw std::runtime_error("invalid Play tick batch");
        auto& sounds=scene(handle).sounds;
        sounds=0;
        for (int i=0;i<ticks;i++) sounds|=ag::step_game(g,{x,y,i==0 && jump,boost!=0}).mask;
        return static_cast<jint>(g.loot.score);
    });
}

extern "C" JNIEXPORT void JNICALL
Java_org_alexgordon_terrain_NativeLevel_respawnAtCheckpoint(JNIEnv* env, jclass, jlong handle) {
    jni<int>(env,0,[&] {
        ag::respawn_at_checkpoint(play(handle));
        scene(handle).sounds=0;
        return 1;
    });
}

extern "C" JNIEXPORT void JNICALL
Java_org_alexgordon_terrain_NativeLevel_restartLevel(JNIEnv* env, jclass, jlong handle) {
    jni<int>(env,0,[&] {
        auto& s=scene(handle);
        play(handle);
        s.game=s.start;
        s.sounds=0;
        return 1;
    });
}

extern "C" JNIEXPORT jintArray JNICALL
Java_org_alexgordon_terrain_NativeLevel_saveState(JNIEnv* env, jclass, jlong handle) {
    return jni<jintArray>(env,nullptr,[&] {
        auto& g=play(handle);
        auto state=ag::save_progress(*scene(handle).start,g);
        std::vector<jint> values(state.begin(),state.end());
        return integers(env,values.data(),static_cast<jsize>(values.size()));
    });
}

extern "C" JNIEXPORT void JNICALL
Java_org_alexgordon_terrain_NativeLevel_restoreState(JNIEnv* env, jclass, jlong handle, jintArray data) {
    jni<int>(env,0,[&] {
        auto& g=play(handle);
        if (!data) throw std::runtime_error("missing save data");
        std::vector<jint> state(env->GetArrayLength(data));
        env->GetIntArrayRegion(data,0,static_cast<jsize>(state.size()),state.data());
        if (env->ExceptionCheck()) return 0;
        ag::restore_progress(*scene(handle).start,g,{state.begin(),state.end()});
        scene(handle).sounds=0;
        return 1;
    });
}

extern "C" JNIEXPORT jintArray JNICALL
Java_org_alexgordon_terrain_NativeLevel_view(JNIEnv* env, jclass, jlong handle, jint w, jint h) {
    return jni<jintArray>(env,nullptr,[&] {
        const auto& g=play(handle);
        auto v=ag::camera_view(g.camera,g.map_w,g.map_h,w,h);
        const jint origin[]={v.x,v.y};
        return integers(env,origin,2);
    });
}

extern "C" JNIEXPORT jintArray JNICALL
Java_org_alexgordon_terrain_NativeLevel_progress(JNIEnv* env, jclass, jlong handle) {
    return jni<jintArray>(env,nullptr,[&] {
        const auto& g=play(handle);
        int defeated=0, total=0;
        for (const auto& enemy:g.enemies.list) if (enemy.kind!=ag::Species::mine) {
            ++total;
            if (!enemy.active || enemy.state==16) ++defeated;
        }
        jint values[]={jint(g.loot.coins),jint(g.loot.total_coins),jint(g.loot.stars),jint(g.loot.star_slots),
                       jint(g.loot.score),jint(g.checkpoints.current),jint(g.lives),jint(g.health),
                       jint(g.outcome),jint(std::min(g.outcome_ticks,1000000)),
                       g.hero.swimming ? 1000*g.hero.air/ag::PlatformPlayer::full_air : -1,
                       jint(g.hero.grip),jint(g.elapsed_ticks()/100),jint(g.goal.seconds),
                       jint(g.goal.required),jint(g.loot.treasure),jint(g.goal.found),jint(g.goal.secrets.size()),
                       jint(g.hint),(g.freeze_ticks+99)/100,(g.sleep_ticks+99)/100,
                       (g.lava_ticks+99)/100,(g.ice_ticks+99)/100,jint(scene(handle).sounds),
                       defeated,total,g.goal.notice_ticks,jint(g.loot.score-scene(handle).start->loot.score),
                       jint(g.loot.treasure_value)};
        return integers(env,values,jsize(std::size(values)));
    });
}

extern "C" JNIEXPORT jintArray JNICALL
Java_org_alexgordon_terrain_NativeLevel_pixels(JNIEnv* env, jclass, jlong handle, jint x, jint y, jint w, jint h) {
    return jni<jintArray>(env,nullptr,[&] {
        auto& s=scene(handle);
        if (w<=0 || h<=0 || jlong(w)*h > 2*1024*1024) throw std::runtime_error("invalid viewport size");
        auto texture=[&](const std::string& key) -> const ag::Image& {
            auto it=s.textures.find(key);
            if (it==s.textures.end()) throw std::runtime_error("sprite not loaded: "+key);
            return it->second;
        };
        ag::Rect view{x,y,w,h};
        if (!s.game) {
            auto img=ag::render(s.tiles,view,texture);
            if (s.player) ag::draw_standing_player(img,view,*s.player,texture(s.player->sprite));
            return pixels_of(env,img);
        }
        return pixels_of(env,play_frame(s,x,y,w,h));
    });
}

// The Play loop's path: draws into the reused frame and packs straight into the caller's array.
extern "C" JNIEXPORT void JNICALL
Java_org_alexgordon_terrain_NativeLevel_pixelsInto(JNIEnv* env, jclass, jlong handle, jint x, jint y, jint w, jint h,
                                                   jboolean half, jintArray out) {
    jni<int>(env,0,[&] {
        auto& s=scene(handle);
        auto size=[&](jlong n) { return half ? (n+1)/2 : n; };
        if (!out || env->GetArrayLength(out)<size(w)*size(h)) throw std::runtime_error("frame buffer too small");
        const auto& img=play_frame(s,x,y,w,h,half);
        auto* dst=static_cast<jint*>(env->GetPrimitiveArrayCritical(out,nullptr));
        if (!dst) return 0;
        const ag::Pixel* src=img.pixels.data();
        if (half) {
            std::size_t i=0;
            for (int row=0;row<h;row+=2)
                for (int col=0;col<w;col+=2)
                    dst[i++]=jint(argb(src[std::size_t(row)*w+col]));
        } else {
            for (std::size_t i=0, n=img.pixels.size(); i<n; ++i) dst[i]=jint(argb(src[i]));
        }
        env->ReleasePrimitiveArrayCritical(out,dst,0);
        return 1;
    });
}

extern "C" JNIEXPORT void JNICALL
Java_org_alexgordon_terrain_NativeLevel_dispose(JNIEnv*, jclass, jlong handle) {
    delete reinterpret_cast<Scene*>(handle);
}
