#include "particles.hpp"

#include <algorithm>
#include <cmath>
#include <stdexcept>

namespace ag {
void ParticleSystem::spawn(unsigned style, unsigned sprite, Point at, Point v, int life_ms, float angle) {
    if (style>=styles.size() || sprite>=styles[style].sprites.size() || life_ms<=0)
        throw std::runtime_error("invalid particle");
    live.push_back({style,sprite,at.x,at.y,v.x,v.y,angle,0,life_ms});
}

void ParticleSystem::step() {
    live.erase(std::remove_if(live.begin(),live.end(),[](Particle& p) { p.age+=10; return p.age>p.life; }),live.end());
    for (auto& p : live) {
        const auto& s=styles[p.style];
        p.x+=p.vx;
        p.y+=p.vy;
        p.vy+=s.gravity;
        p.vx*=s.drag;
        p.vy*=s.drag;
    }
}

void ParticleSystem::draw(Image& out, Rect view, const LoadSprite& load) const {
    if (out.w!=view.w || out.h!=view.h) throw std::runtime_error("particle viewport mismatch");
    for (const auto& p : live) {
        const auto& s=styles[p.style];
        float f=std::clamp(float(p.age)/p.life,0.f,1.f);
        const ParticleKey *a, *b;
        float t;
        if (f<s.t1) { a=&s.keys[0]; b=&s.keys[1]; t=s.t1>0 ? f/s.t1 : 1; }
        else { a=&s.keys[1]; b=&s.keys[2]; t=s.t1<1 ? (f-s.t1)/(1-s.t1) : 1; }
        auto mix=[&](float x, float y) { return x+(y-x)*t; };
        float scale=mix(a->scale,b->scale);
        int alpha=int(std::lround(mix(a->a,b->a)));
        if (scale<=0.01f || alpha<=0) continue;
        int tr=int(std::lround(mix(a->r,b->r))), tg=int(std::lround(mix(a->g,b->g))), tb=int(std::lround(mix(a->b,b->b)));
        const Image& img=load(s.sprites[p.sprite]);
        double rot=(s.rotated ? p.angle : 0.f)+mix(a->rotation,b->rotation);
        double c=std::cos(rot), sn=std::sin(rot), hw=img.w*scale/2.0, hh=img.h*scale/2.0;
        double ex=std::abs(c)*hw+std::abs(sn)*hh, ey=std::abs(sn)*hw+std::abs(c)*hh;
        double cx=p.x-view.x, cy=p.y-view.y;
        int x0=std::max(0,int(std::floor(cx-ex))), x1=std::min(out.w,int(std::ceil(cx+ex)));
        int y0=std::max(0,int(std::floor(cy-ey))), y1=std::min(out.h,int(std::ceil(cy+ey)));
        double inv=1/scale;
        for (int y=y0; y<y1; ++y) {
            double dy=y+0.5-cy;
            for (int x=x0; x<x1; ++x) {
                double dx=x+0.5-cx;
                // Positive angles turn counter-clockwise on screen, as for map quads (0x40782c).
                int u=int(std::floor((c*dx-sn*dy)*inv+img.w/2.0)), v=int(std::floor((sn*dx+c*dy)*inv+img.h/2.0));
                if (u<0 || v<0 || u>=img.w || v>=img.h) continue;
                Pixel src=img.pixels[std::size_t(v)*img.w+u];
                int coverage=src.a*alpha/255;
                if (!coverage) continue;
                auto& d=out.pixels[std::size_t(y)*out.w+x];
                if (s.additive) {
                    d.r=std::uint8_t(std::min(255,d.r+src.r*tr*coverage/65025));
                    d.g=std::uint8_t(std::min(255,d.g+src.g*tg*coverage/65025));
                    d.b=std::uint8_t(std::min(255,d.b+src.b*tb*coverage/65025));
                } else {
                    blend_over(d,{std::uint8_t(src.r*tr/255),std::uint8_t(src.g*tg/255),std::uint8_t(src.b*tb/255),
                                  std::uint8_t(coverage)});
                }
            }
        }
    }
}
}
