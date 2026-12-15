#include "platforms.hpp"
#include "map_reader.hpp"

#include <algorithm>
#include <cmath>
#include <stdexcept>

namespace ag {
namespace {
void shatter(Platform& item,ParticleSystem& debris) {
    item.timer=item.period;
    const auto& t=item.tile;
    for (unsigned i=0;i<9;++i)
        debris.spawn(0,i%3,{t.x+t.ox+t.width*.5f,t.y+t.oy+t.height*.5f},
                     {float(i)-4,-3.f-float((i*7)%5)},450+i*15,i*2.4f);
}

void sides(std::vector<Segment>& lines,const PlatformPlayer& p,float left,float right,float top,float bottom) {
    // Do not push a passenger sideways when the support moves under their feet.
    float x=p.position.x+p.body.x;
    if (x+p.body.w<=left+.002f) lines.push_back({left,bottom,left,top,bottom-top,3});
    else if (x>=right-.002f) lines.push_back({right,top,right,bottom,bottom-top,3});
}

void roll(Platform& barrel,PlatformPlayer& p,Controls& input,bool riding,const std::vector<Segment>& lines) {
    auto& t=barrel.tile;
    auto& v=barrel.velocity;
    float x=p.position.x+p.body.x, y=p.position.y+p.body.y;
    float gap=input.x>0 ? barrel.left()-x-p.body.w : x-barrel.left()-t.width;
    bool pushing=gap>=-.002f && gap<5 && y<barrel.top()+t.height && y+p.body.h>barrel.top()+10;
    if (!p.dying && !p.winning && !p.swimming && input.x && (riding || pushing)) {
        v.x=input.x*(riding ? 4.f : 3.f);
        if (riding && !input.jump) {
            p.face_left=input.x<0;
            input.x=0;
        }
    }
    v.y=std::min(v.y+.5f,8.f);
    Point at{t.x,t.y};
    move_body(at,v,{int(t.ox),int(t.oy),int(t.width),int(t.height)},lines);
    t.angle=std::fmod(t.angle-(at.x-t.x)*360.f/(3.14159265f*t.width),360.f);
    t.x=at.x;
    t.y=at.y;
}
}

Platforms::Platforms() {
    debris.styles.push_back({{"fx/wood1","fx/wood2","fx/wood3"},false,true,.32f,.98f,.65f,
        {{{1,0,255,255,255,255},{.85f,3.9f,255,255,255,255},{.5f,6.28f,255,255,255,0}}}});
}

float Press::extension(std::uint64_t tick) const {
    int t=int((tick+offset)%(fall+hold+rise));
    if (t<fall) {
        float u=float(t)/fall;
        return travel*u*u;
    }
    // The first 2-3 press rises immediately after impact and pauses at the top (46:21-46:24).
    return travel*std::max(0.f,1-(t-fall)/float(rise));
}

Platforms read_platforms(const Bytes& bytes,const Map& map,std::vector<Segment>& lines) {
    Platforms platforms;
    for (unsigned i=0;i<map.instances.size();++i) {
        auto b=map.instances[i];
        auto type=map.definitions[b.tag].tag;
        if (type==209) {
            platforms.rotator_backs.push_back(detail::read_quad(bytes,map,i));
            continue;
        }
        if (type!=1101 && type!=1102 && type!=1117 && type!=208 && type!=1110 && type!=1112 && type!=1116) continue;
        auto props=detail::numeric_properties(bytes,b);
        if (type==1110) {
            auto t=detail::read_quad(bytes,map,i);
            Press press{t.x+t.ox,t.x+t.ox+t.width,t.y+t.oy+t.height,detail::signed_offset(props.at(105)),
                        int(props.at(106))/10,int(props.at(109))/10,int(props.at(107))/10,int(props.at(110))/10};
            if (props.at(104)!=0 || press.travel<=0 || press.fall<=0 || press.rise<=0 ||
                press.hold<0 || press.offset<0 || t.angle!=0)
                throw std::runtime_error("invalid or unsupported moving press");
            platforms.presses.emplace(i,press);
            continue;
        }
        auto& item=platforms.items.emplace_back();
        item.tile=detail::read_quad(bytes,map,i);
        item.origin={item.tile.x,item.tile.y};
        item.width=item.tile.width;
        if (type==1112 || type==1116) {
            item.kind=type==1112 ? Platform::barrel : Platform::crate;
            item.period=1;
            if (item.tile.angle!=0 || item.width<1 || item.tile.height<1)
                throw std::runtime_error("invalid or unsupported box or barrel");
            // The perspective art extends past the square face on closely packed boxes.
            if (item.kind==Platform::crate) item.width=std::min(item.width,item.tile.height);
        } else if (type==1101) {
            item.kind=Platform::lift;
            item.travel={detail::signed_offset(props.at(54)),detail::signed_offset(props.at(55))};
            item.stretch=detail::signed_offset(props.at(62));
            item.offset=int(props.at(53))/10;
            item.period=int(props.at(56))/10;
            item.pause=int(props.at(61))/10;
            if (item.width+item.stretch<=0 || item.pause<0 || item.offset<0)
                throw std::runtime_error("invalid lift dimensions or timing");
        } else if (type==1102) {
            item.kind=item.tile.sprite=="objects/other/jumppad0" ? Platform::single_use : Platform::spring;
            if (props.at(70)==14) {
                item.kind=Platform::rotator;
                item.rotation_speed=detail::signed_offset(props.at(136));
            }
            item.impulse={detail::signed_offset(props.at(67))/100,detail::signed_offset(props.at(68))/100};
            item.thrust=-detail::signed_offset(props.at(103))/100;
            item.period=int(props.at(69))/10;
        } else {
            item.kind=type==208 ? Platform::fragile : Platform::falling;
            item.period=type==208 ? 3 : int(props.at(137))/10;
            // WRF bit 8 marks the authored collision faces. Keep these with the piece,
            // otherwise an invisible floor remains after it breaks or drops.
            auto& tile=item.tile;
            float left=tile.x+tile.ox, top=tile.y+tile.oy;
            for (auto& line:lines) {
                if (!(line.tag&8) || (line.tag&16)) continue;
                if (std::min(line.x1,line.x2)<left || std::max(line.x1,line.x2)>left+tile.width ||
                    std::min(line.y1,line.y2)<top || std::max(line.y1,line.y2)>top+tile.height) continue;
                item.surfaces.push_back(line);
                line.tag|=16;
                if (line.x1<line.x2) item.inset=line.y1-top;
            }
            if (item.surfaces.empty()) throw std::runtime_error("missing dynamic WRF surface");
        }
        if (item.period<1) throw std::runtime_error("invalid platform period");
    }
    for (auto& t:platforms.items) if (t.kind==Platform::rotator) {
        auto& backs=platforms.rotator_backs;
        auto back=std::find_if(backs.begin(),backs.end(),[&](const Tile& b) {
            return b.x==t.tile.x && b.y==t.tile.y;
        });
        if (back==backs.end() || t.rotation_speed==0) throw std::runtime_error("invalid rotating jump pad");
        t.offset=int(back-backs.begin());
    }
    return platforms;
}

bool Platforms::advance(PlatformPlayer& p, std::vector<Segment>& lines, std::uint64_t tick, Controls& input) {
    debris.step();
    for (unsigned i=0;i<items.size();++i) {
        auto& item=items[i];
        if (item.broken()) continue;
        auto& t=item.tile;
        Point before{t.x,t.y};
        if (item.kind==Platform::rotator) {
            t.angle=std::fmod((tick+1)*double(item.rotation_speed)/100,360.);
            rotator_backs.at(item.offset).angle=t.angle;
            if (p.rotator==int(i) && input.jump && !p.dying && !p.winning) {
                float radians=t.angle*3.14159265f/180;
                float x=-std::sin(radians),y=std::cos(radians);
                p.rotator=-1;
                p.release_ticks=20;
                bounce_player(p,0,item.period);
                p.velocity={-item.impulse.y*x,item.impulse.y*y};
                p.boost_x=item.thrust*x;
                p.boost_power=item.thrust*y;
                input.jump=false;
            }
        } else if (item.kind==Platform::barrel) {
            bool moving=std::abs(item.velocity.x)>1;
            roll(item,p,input,rider==int(i),lines);
            if (moving && std::abs(t.x-before.x)<.001f) {
                shatter(item,debris);
                continue;
            }
        } else if (item.kind==Platform::lift) {
            int half=item.pause+item.period;
            int time=int((tick+item.offset)%(2*half));
            float u=std::clamp(float(time%half-item.pause)/item.period,0.f,1.f);
            // Interpolation between the two authored endpoints is a port approximation.
            u=(1-std::cos(u*3.14159265f))*0.5f;
            if (time>=half) u=1-u;
            t.x=item.origin.x+item.travel.x*u;
            t.y=item.origin.y+item.travel.y*u;
            t.width=item.width+item.stretch*u;
            t.ox=-t.width/2;
        } else if (item.kind==Platform::falling && item.timer) {
            int elapsed=++item.timer-item.period;
            if (elapsed>0) t.y=item.origin.y+0.12f*elapsed*elapsed;
            if (elapsed>=200) {
                t.y=item.origin.y;
                item.timer=0;
                if (rider==int(i)) rider=-1;
            }
        } else if (item.kind==Platform::spring && item.timer) --item.timer;
        if (rider==int(i) && p.grounded && !p.dying) {
            Point delta{t.x-before.x,t.y-before.y};
            move_body(p.position,delta,p.body,lines);
        }
    }
    for (const auto& item:items) {
        if (item.broken() || item.kind==Platform::rotator) continue;
        if (item.kind==Platform::fragile) {
            lines.insert(lines.end(),item.surfaces.begin(),item.surfaces.end());
            continue;
        }
        float left=item.left(), right=item.right();
        if (item.kind==Platform::crate || item.kind==Platform::barrel) {
            if (p.position.x+p.body.x>right+64 || p.position.x+p.body.x+p.body.w<left-64) continue;
            sides(lines,p,left,right,item.top(),item.top()+item.tile.height);
        }
        // Down drops through ledges, not through a trampoline or falling platform onto empty space.
        lines.push_back({left,item.top(),right,item.top(),right-left,item.kind==Platform::lift ? 2u : 8u});
    }
    rider=-1;
    bool crushed=false;
    for (const auto& [id,press]:presses) {
        float bottom=press.base+press.extension(tick+1);
        float x=p.position.x+p.body.x, y=p.position.y+p.body.y;
        if (y>bottom+64 || y+p.body.h<=press.base || x>=press.right+64 || x+p.body.w<=press.left-64) continue;
        sides(lines,p,press.left,press.right,press.base,bottom);
        if (y>=bottom-.002f) lines.push_back({press.right,bottom,press.left,bottom,press.right-press.left,3});
        else if (x<press.right && x+p.body.w>press.left && bottom>press.base+press.extension(tick))
            crushed=true;
    }
    return crushed;
}

std::optional<Point> Platforms::land(PlatformPlayer& hero,float previous_y) {
    if (hero.dying || hero.winning || hero.swimming || hero.grip>=0 || hero.rotator>=0) return {};
    float x=hero.position.x+hero.body.x, feet=hero.position.y+hero.body.y+hero.body.h;
    Platform* box=nullptr;
    float closest=0;
    for (unsigned i=0;i<items.size();++i) {
        auto& item=items[i];
        if (item.broken()) continue;
        float left=item.left();
        if (x>=item.right() || x+hero.body.w<=left) continue;
        if (item.kind==Platform::rotator) {
            if (!hero.release_ticks && feet>item.top() && feet-hero.body.h<item.top()+item.tile.height) {
                hero.position={item.tile.x,item.tile.y-hero.body.y-hero.body.h*.5f};
                hero.velocity={};
                hero.jump_ticks=hero.boost_ticks=0;
                hero.grounded=hero.air_jump=hero.rolling=false;
                hero.rotator=int(i);
                hero.action=Action::stand;
                hero.phase=0;
                return {};
            }
            continue;
        }
        if (item.kind==Platform::fragile) {
            for (const auto& s:item.surfaces) {
                if (s.y1!=s.y2) continue;
                bool landed=s.x1<s.x2 && hero.grounded && hero.position.y>previous_y && std::abs(feet-s.y1)<0.01f;
                bool bumped=s.x1>s.x2 && hero.position.y<previous_y && std::abs(hero.position.y+hero.body.y-s.y1)<0.01f;
                if (landed || bumped) { ++item.timer; break; }
            }
            continue;
        }
        if (!hero.grounded || std::abs(feet-item.top())>0.01f) continue;
        if (item.kind==Platform::crate) {
            float distance=std::abs(x+hero.body.w/2.f-left-item.width/2);
            if (previous_y<hero.position.y && (!box || distance<closest)) {
                box=&item;
                closest=distance;
            }
            continue;
        }
        if (item.kind==Platform::spring || item.kind==Platform::single_use) {
            bounce_player(hero,-item.impulse.y,item.period);
            hero.velocity.x+=item.impulse.x;
            hero.boost_power=item.thrust;
            item.timer=item.kind==Platform::single_use ? item.period : 20;
        } else {
            rider=int(i);
            if (item.kind==Platform::falling && !item.timer) item.timer=1;
        }
        break;
    }
    if (box) {
        shatter(*box,debris);
        bounce_player(hero,1.6f,16);
        return Point{box->left()+box->width/2,box->top()+box->tile.height/2};
    }
    return {};
}

void Platforms::draw(Image& out,Rect view,const LoadSprite& load) const {
    draw_tiles(out,view,rotator_backs,load);
    for (const auto& item:items) {
        const auto& t=item.tile;
        if (item.broken() || item.kind==Platform::rotator) continue;
        if (t.x+t.ox>view.x+view.w || t.x+t.ox+t.width<view.x ||
            item.top()>view.y+view.h || item.top()+t.height<view.y) continue;
        Shift compression{};
        if (item.kind==Platform::spring && item.timer)
            compression.y=10*std::sin(item.timer*3.14159265f/20);
        draw_shaped(out,view,t,load(t.sprite),compression,0);
        if (item.kind==Platform::fragile && item.timer)
            draw_player_frame(out,view,{t.x+t.ox,t.y+t.oy},load("objects/crack/crack"),9,item.timer*3-1,0,0,false);
    }
    debris.draw(out,view,load);
}

void Platforms::draw_rotators(Image& out,Rect view,const LoadSprite& load) const {
    for (const auto& item:items) if (item.kind==Platform::rotator)
        draw_tiles(out,view,{item.tile},load);
}
}
