#include "terrain.hpp"
#include <jni.h>
#include <algorithm>
#include <memory>
#include <set>
#include <stdexcept>
#include <unordered_map>

namespace {
struct Scene {
    std::vector<ag::Tile> tiles;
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
}

extern "C" JNIEXPORT jlong JNICALL
Java_org_alexgordon_terrain_NativeLevel_open(JNIEnv* env, jclass, jbyteArray map) {
    return jni<jlong>(env, 0, [&] {
        auto data = bytes(env, map);
        auto s = std::make_unique<Scene>();
        s->tiles = ag::read_terrain(data, ag::read_map(data));
        for (const auto& tile : s->tiles) s->keys.insert(tile.sprite);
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

extern "C" JNIEXPORT jintArray JNICALL
Java_org_alexgordon_terrain_NativeLevel_pixels(JNIEnv* env, jclass, jlong handle, jint x, jint y, jint w, jint h) {
    return jni<jintArray>(env,nullptr,[&] {
        const auto& s=scene(handle);
        if (w<=0 || h<=0 || jlong(w)*h > 2*1024*1024) throw std::runtime_error("invalid viewport size");
        auto img=ag::render(s.tiles,{x,y,w,h},[&](const std::string& key) {
            auto it=s.textures.find(key);
            if (it==s.textures.end()) throw std::runtime_error("sprite not loaded: "+key);
            return it->second;
        });
        std::vector<jint> out(img.pixels.size());
        std::transform(img.pixels.begin(),img.pixels.end(),out.begin(),[](ag::Pixel p){
            return jint((std::uint32_t(p.a)<<24)|(std::uint32_t(p.r)<<16)|(std::uint32_t(p.g)<<8)|p.b);
        });
        return integers(env,out.data(),static_cast<jsize>(out.size()));
    });
}

extern "C" JNIEXPORT void JNICALL
Java_org_alexgordon_terrain_NativeLevel_dispose(JNIEnv*, jclass, jlong handle) {
    delete reinterpret_cast<Scene*>(handle);
}
