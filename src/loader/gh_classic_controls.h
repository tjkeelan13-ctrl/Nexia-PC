// Read only ordinary bind/unbind records from GoldSrc or Source config.cfg.
// Commands, paths, aliases, arbitrary strings and personal settings are never
// executed, retained or logged. Values are Windows VKs or discrete wheel steps.
#pragma once
#include <algorithm>
#include <array>
#include <cstdint>
#include <string>
#include <string_view>

namespace ghclassic {
enum Action { Forward, Back, Left, Right, Jump, Count };
constexpr int WheelUp=256, WheelDown=257;
using Keys=std::array<int,Count>;
constexpr Keys DefaultKeys{'W','S','A','D',32};
inline bool Equal(std::string_view a,std::string_view b)
{
    if (a.size()!=b.size()) return false;
    for (size_t i=0;i<a.size();++i) {
        char c=a[i];
        if (c>='A' && c<='Z') c=char(c-'A'+'a');
        if (c!=b[i]) return false;
    }
    return true;
}
inline int Key(std::string_view name)
{
    if (name.size()==1) {
        const char c=name[0];
        if (c>='a' && c<='z') return c-'a'+'A';
        if ((c>='A' && c<='Z') || (c>='0' && c<='9')) return c;
    }
    struct Entry { std::string_view name; int vk; };
    constexpr Entry named[]={{"space",32},{"enter",13},{"tab",9},{"backspace",8},{"escape",27},
        {"shift",16},{"ctrl",17},{"alt",18},{"capslock",20},{"uparrow",38},{"downarrow",40},
        {"leftarrow",37},{"rightarrow",39},{"home",36},{"end",35},{"ins",45},{"del",46},
        {"pgup",33},{"pgdn",34},{"mouse1",1},{"mouse2",2},{"mouse3",4},
        {"mwheelup",WheelUp},{"mwheeldown",WheelDown},{"[",219},{"]",221},{"-",189},{"=",187},
        {",",188},{".",190},{"/",191},{"semicolon",186},{"'",222},{"kp_enter",13},
        {"kp_end",97},{"kp_downarrow",98},{"kp_pgdn",99},{"kp_leftarrow",100},{"kp_5",101},
        {"kp_rightarrow",102},{"kp_home",103},{"kp_uparrow",104},{"kp_pgup",105},{"kp_ins",96}};
    for (const auto& item:named) if (Equal(name,item.name)) return item.vk;
    if (name.size()>=2 && name.size()<=3 && (name[0]=='f'||name[0]=='F')) {
        int f=0;
        for (char c:name.substr(1)) { if (c<'0'||c>'9') return 0; f=f*10+c-'0'; }
        if (f>=1 && f<=12) return 111+f;
    }
    return 0;
}
inline std::string_view Token(std::string_view& line)
{
    const auto start=line.find_first_not_of(" \t\r");
    if (start==line.npos) { line={}; return {}; }
    line.remove_prefix(start);
    if (line.starts_with("//")) { line={}; return {}; }
    if (line.front()=='"') {
        line.remove_prefix(1);
        const auto end=line.find('"');
        if (end==line.npos) { line={}; return {}; }
        const auto token=line.substr(0,end);
        line.remove_prefix(end+1);
        return token;
    }
    const auto end=line.find_first_of(" \t\r");
    const auto token=line.substr(0,end);
    line=end==line.npos ? std::string_view{} : line.substr(end);
    return token;
}
inline Keys ReadConfig(std::string_view config)
{
    std::array<int,WheelDown+1> actions{};
    actions.fill(-1);
    for (int i=0;i<Count;++i) actions[DefaultKeys[i]]=i;
    if (config.starts_with("\xef\xbb\xbf")) config.remove_prefix(3);
    constexpr std::string_view names[]{"+forward","+back","+moveleft","+moveright","+jump"};
    while (!config.empty()) {
        const auto end=config.find('\n');
        auto line=config.substr(0,end);
        config=end==config.npos ? std::string_view{} : config.substr(end+1);
        const auto cmd=Token(line);
        if (Equal(cmd,"unbindall")) { if (Token(line).empty()) actions.fill(-1); continue; }
        if (!Equal(cmd,"bind") && !Equal(cmd,"unbind")) continue;
        const auto key=Key(Token(line));
        if (!key) continue;
        if (Equal(cmd,"unbind")) { if (Token(line).empty()) actions[key]=-1; continue; }
        auto value=Token(line);
        if (value.empty() || !Token(line).empty()) continue;
        actions[key]=-1; // Rebinding W to another command also removes it from +forward.
        for (int i=0;i<Count;++i) if (Equal(value,names[i])) actions[key]=i;
    }
    Keys result{};
    for (int i=0;i<Count;++i) {
        if (actions[DefaultKeys[i]]==i) result[i]=DefaultKeys[i];
        else {
            const auto hit=std::find(actions.begin(),actions.end(),i);
            if (hit!=actions.end()) result[i]=int(hit-actions.begin());
        }
    }
    return result;
}

struct Movement {
    unsigned held{};
    bool neutralSeen{};
    unsigned Poll(int x,int y,int dead) {
        dead=std::clamp(dead,0,30000);
        const int release=dead*3/4;
        if (!neutralSeen) {
            // Even with a zero custom deadzone, a resting stick can report a
            // small offset. Use this tolerance only when arming movement.
            const int neutral = (std::max)(release, 750);
            neutralSeen=x>=-neutral && x<=neutral && y>=-neutral && y<=neutral;
            return 0;
        }
        const int strength[]{y,-y,-x,x};
        unsigned next=0;
        for (int i=0;i<4;++i)
            if (strength[i]>((held&(1u<<i)) ? release : dead)) next|=1u<<i;
        held=next;
        return held;
    }
};
}
