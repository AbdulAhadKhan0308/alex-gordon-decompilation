#include "player.hpp"
#include "collectibles.hpp"
#include "checkpoints.hpp"
#include "scenery.hpp"
#include "camera.hpp"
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
    std::optional<ag::PlatformPlayer> motion;
    std::vector<ag::Segment> lines;
    ag::LevelCollectibles loot;
    ag::Checkpoints checkpoints;
    ag::Scenery scenery;
    ag::FollowCamera camera;
    int map_w{}, map_h{};
    std::uint64_t ticks{};
    std::set<std::string> keys;
    std::unordered_map<std::string, ag::Image> textures;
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

jintArray integers(JNIEnv* env, const jint* data, jsize size) {
    auto result = env->NewIntArray(size);
    if (result) env->SetIntArrayRegion(result, 0, size, data);
    return result;
}

jintArray pixels_of(JNIEnv* env, const ag::Image& img) {
    std::vector<jint> out(img.pixels.size());
    std::transform(img.pixels.begin(),img.pixels.end(),out.begin(),[](ag::Pixel p){
        return jint((std::uint32_t(p.a)<<24)|(std::uint32_t(p.r)<<16)|(std::uint32_t(p.g)<<8)|p.b);
    });
    return integers(env,out.data(),static_cast<jsize>(out.size()));
}
}

extern "C" JNIEXPORT jlong JNICALL
Java_org_alexgordon_terrain_NativeLevel_open(JNIEnv* env, jclass, jbyteArray map, jbyteArray wrf, jbyteArray ini,
                                           jbyteArray bonus, jbyteArray checkpoint) {
    return jni<jlong>(env, 0, [&] {
        auto data = bytes(env, map);
        auto s = std::make_unique<Scene>();
        auto index = ag::read_map(data);
        s->tiles = ag::read_terrain(data, index);
        for (const auto& tile : s->tiles) s->keys.insert(tile.sprite);
        if (wrf || ini) {
            auto lines=ag::read_wrf(bytes(env,wrf));
            auto cat=bytes(env,ini);
            s->player = ag::standing_player(ag::read_player_spawn(data,index),lines,cat);
            s->keys.insert(s->player->sprite);
            if (bonus || checkpoint) {
                s->motion=ag::platform_player(*s->player,cat);
                s->lines=std::move(lines);
                for (const auto& a:s->motion->animations) s->keys.insert(a.sprite);
                s->loot=ag::read_collectibles(data,index,bytes(env,bonus));
                for (const auto& c:s->loot.items) s->keys.insert(c.sprite);
                s->checkpoints=ag::read_checkpoints(data,index,bytes(env,checkpoint));
                if (!s->checkpoints.markers.empty())
                    for (const auto& a:s->checkpoints.animations) s->keys.insert(a.sprite);
                s->scenery=ag::split_scenery(ag::read_scenery_layers(data,index),"player");
                for (const auto* groups : {&s->scenery.back,&s->scenery.front})
                    for (const auto& g:*groups) for (const auto& q:g.quads) s->keys.insert(q.sprite);
                s->map_w=index.width;
                s->map_h=index.height;
                s->camera.snap(ag::camera_target(*s->motion));
            }
        } else if (bonus || checkpoint) {
            throw std::runtime_error("Play needs level collision and hero data");
        }
        return reinterpret_cast<jlong>(s.release());
    });
}

extern "C" JNIEXPORT jobjectArray JNICALL
Java_org_alexgordon_terrain_NativeLevel_keys(JNIEnv* env, jclass, jlong handle) {
    return jni<jobjectArray>(env, nullptr, [&]() -> jobjectArray {
        const auto& keys = scene(handle).keys;
        auto strings = env->FindClass("java/lang/String");
        if (!strings) return nullptr;
        auto result = env->NewObjectArray(static_cast<jsize>(keys.size()), strings, nullptr);
        if (!result) return nullptr;
        jsize i=0;
        for (const auto& key : keys) {
            auto value = env->NewStringUTF(key.c_str());
            if (!value) return nullptr;
            env->SetObjectArrayElement(result, i++, value);
            env->DeleteLocalRef(value);
            if (env->ExceptionCheck()) return nullptr;
        }
        return result;
    });
}

extern "C" JNIEXPORT void JNICALL
Java_org_alexgordon_terrain_NativeLevel_put(JNIEnv* env, jclass, jlong handle, jstring name,
                                            jint w, jint h, jintArray rgb, jbyteArray mask) {
    jni<int>(env, 0, [&] {
        auto& s = scene(handle);
        if (!name || !rgb || w<=0 || h<=0 || jlong(w)*h > 4*1024*1024 || env->GetArrayLength(rgb)!=jlong(w)*h)
            throw std::runtime_error("invalid sprite dimensions or pixels");
        const char* text=env->GetStringUTFChars(name,nullptr);
        if (!text) return 0;
        auto key = s.keys.find(text);
        env->ReleaseStringUTFChars(name,text);
        if (key==s.keys.end()) throw std::runtime_error("unexpected sprite key");
        ag::Image image(w,h);
        std::vector<jint> row(w);
        for (int y=0; y<h; ++y) {
            env->GetIntArrayRegion(rgb,y*w,w,row.data());
            if (env->ExceptionCheck()) return 0;
            for (int x=0; x<w; ++x) {
                auto p=static_cast<std::uint32_t>(row[x]);
                image.pixels[std::size_t(y)*w+x] = {std::uint8_t(p>>16),std::uint8_t(p>>8),std::uint8_t(p),255};
            }
        }
        if (mask) ag::apply_mask(image,bytes(env,mask));
        s.textures.insert_or_assign(*key,std::move(image));
        return 1;
    });
}

extern "C" JNIEXPORT jintArray JNICALL
Java_org_alexgordon_terrain_NativeLevel_world(JNIEnv* env, jclass, jlong handle) {
    return jni<jintArray>(env,nullptr,[&] {
        const auto r=ag::bounds(scene(handle).tiles);
        const jint v[]={r.x,r.y,r.w,r.h};
        return integers(env,v,4);
    });
}

extern "C" JNIEXPORT jfloatArray JNICALL
Java_org_alexgordon_terrain_NativeLevel_anchor(JNIEnv* env, jclass, jlong handle) {
    return jni<jfloatArray>(env,nullptr,[&] {
        const auto& s=scene(handle);
        const auto& player=s.player;
        auto result=env->NewFloatArray(player ? 2 : 0);
        if (result && player) {
            const auto xy0=s.motion ? s.motion->position : player->rest;
            const jfloat xy[]={xy0.x,xy0.y};
            env->SetFloatArrayRegion(result,0,2,xy);
        }
        return result;
    });
}

extern "C" JNIEXPORT jint JNICALL
Java_org_alexgordon_terrain_NativeLevel_step(JNIEnv* env, jclass, jlong handle, jint ticks, jint direction, jboolean jump) {
    return jni<jint>(env,0,[&] {
        auto& s=scene(handle);
        if (!s.motion || ticks<0 || ticks>12) throw std::runtime_error("invalid Play tick batch");
        auto& p=*s.motion;
        for (int i=0;i<ticks;i++) {
            ag::step_player(p,s.lines,direction,i==0 && jump);
            s.camera.follow(ag::camera_target(p));
            s.checkpoints.step(p);
            s.loot.collect({int(std::floor(p.position.x))+p.body.x,
                int(std::floor(p.position.y))+p.body.y,p.body.w,p.body.h});
            ++s.ticks;
        }
        return static_cast<jint>(s.loot.score);
    });
}

extern "C" JNIEXPORT void JNICALL
Java_org_alexgordon_terrain_NativeLevel_respawnAtCheckpoint(JNIEnv* env, jclass, jlong handle) {
    jni<int>(env,0,[&] {
        auto& s=scene(handle);
        if (!s.motion) throw std::runtime_error("respawn requires Play mode");
        ag::respawn_player(*s.motion,s.checkpoints.respawn_anchor(s.player->spawn));
        // Port choice: snap like the camera's lock path rather than scrolling back across the level.
        s.camera.snap(ag::camera_target(*s.motion));
        return 1;
    });
}

extern "C" JNIEXPORT jintArray JNICALL
Java_org_alexgordon_terrain_NativeLevel_view(JNIEnv* env, jclass, jlong handle, jint w, jint h) {
    return jni<jintArray>(env,nullptr,[&] {
        auto& s=scene(handle);
        if (!s.motion) throw std::runtime_error("camera requires Play mode");
        auto v=ag::camera_view(s.camera,s.map_w,s.map_h,w,h);
        const jint origin[]={v.x,v.y};
        return integers(env,origin,2);
    });
}

extern "C" JNIEXPORT jintArray JNICALL
Java_org_alexgordon_terrain_NativeLevel_progress(JNIEnv* env, jclass, jlong handle) {
    return jni<jintArray>(env,nullptr,[&] {
        auto& s=scene(handle);
        if (!s.motion) throw std::runtime_error("level progress requires Play mode");
        jint values[]={jint(s.loot.coins),jint(s.loot.total_coins),jint(s.loot.stars),jint(s.loot.star_slots),
                       jint(s.loot.score),jint(s.checkpoints.current)};
        return integers(env,values,6);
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
        if (!s.motion) {
            auto img=ag::render(s.tiles,view,texture);
            if (s.player) ag::draw_standing_player(img,view,*s.player,texture(s.player->sprite));
            return pixels_of(env,img);
        }
        if (std::abs(jlong(x))>10000000 || std::abs(jlong(y))>10000000 || w>4096 || h>4096)
            throw std::runtime_error("unsupported Play viewport");
        // Each scroll group caches its own layer-space render; actors are redrawn every frame.
        ag::Image img(w,h);
        ag::draw_scenery(img,view,s.scenery.back,texture);
        for (const auto& m:s.checkpoints.markers) {
            const auto& a=s.checkpoints.animations[m.clip];
            ag::draw_player_frame(img,view,m.anchor,texture(a.sprite),a.frames,m.phase/1024,a.offset_x,a.offset_y,false);
        }
        const auto& p=*s.motion;
        const auto& a=p.clip();
        const auto& strip=texture(a.sprite);
        int ox=p.face_left ? 2*p.body.x+p.body.w-strip.w-a.offset_x : a.offset_x;
        ag::draw_player_frame(img,view,p.position,strip,a.frames,p.phase/1024,ox,a.offset_y,p.face_left);
        ag::draw_collectibles(img,view,s.loot,texture,s.ticks);
        ag::draw_scenery(img,view,s.scenery.front,texture);
        return pixels_of(env,img);
    });
}

extern "C" JNIEXPORT void JNICALL
Java_org_alexgordon_terrain_NativeLevel_dispose(JNIEnv*, jclass, jlong handle) {
    delete reinterpret_cast<Scene*>(handle);
}
