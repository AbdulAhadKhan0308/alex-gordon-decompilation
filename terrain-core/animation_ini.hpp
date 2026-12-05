#pragma once

#include "terrain.hpp"

#include <algorithm>
#include <charconv>
#include <initializer_list>
#include <map>
#include <stdexcept>
#include <string_view>

namespace ag::detail {
class AnimationIni {
    using Values = std::map<std::string,std::string,std::less<>>;
    std::map<std::string,Values,std::less<>> sections;
    std::string label, primary;

    static std::string_view trim(std::string_view s) {
        auto first=s.find_first_not_of(" \t\r");
        return first==s.npos ? std::string_view{} : s.substr(first,s.find_last_not_of(" \t\r")-first+1);
    }
public:
    AnimationIni(const Bytes& ini, const char* owner, std::initializer_list<std::string_view> wanted)
        : label(owner), primary(wanted.size() ? *wanted.begin() : std::string_view{}) {
        std::string text(ini.begin(),ini.end());
        std::string_view rest(text);
        Values* group=nullptr;
        while (!rest.empty()) {
            auto end=rest.find('\n');
            auto line=trim(rest.substr(0,end));
            rest.remove_prefix(end==rest.npos ? rest.size() : end+1);
            if (line.empty() || line.front()==';' || line.front()=='#') continue;
            if (line.front()=='[') {
                group=nullptr;
                if (line.back()==']') {
                    auto name=line.substr(1,line.size()-2);
                    if (std::find(wanted.begin(),wanted.end(),name)!=wanted.end())
                        group=&sections[std::string(name)];
                }
            } else if (group) {
                auto eq=line.find('=');
                if (eq==line.npos) throw std::runtime_error("invalid "+label+" animation INI entry");
                if (!group->emplace(trim(line.substr(0,eq)),trim(line.substr(eq+1))).second)
                    throw std::runtime_error("duplicate "+label+" animation INI key");
            }
        }
    }
    const std::string& value(const char* key, std::string_view section={}) const {
        if (section.empty()) section=primary;
        auto group=sections.find(section);
        if (group==sections.end()) throw std::runtime_error("missing "+label+" section: "+std::string(section));
        auto it=group->second.find(key);
        if (it!=group->second.end()) return it->second;
        auto defaults=sections.find("default");
        if (defaults!=sections.end()) {
            it=defaults->second.find(key);
            if (it!=defaults->second.end()) return it->second;
        }
        throw std::runtime_error("missing "+label+" INI key: "+std::string(section)+"."+key);
    }
    int integer(const char* key, std::string_view section={}, int min=-32768, int max=32767) const {
        const auto& text=value(key,section);
        int n;
        auto r=std::from_chars(text.data(),text.data()+text.size(),n);
        if (r.ec!=std::errc{} || r.ptr!=text.data()+text.size() || n<min || n>max)
            throw std::runtime_error("invalid "+label+" INI integer: "+key);
        return n;
    }
};
}
