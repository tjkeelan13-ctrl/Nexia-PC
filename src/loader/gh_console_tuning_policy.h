// Fixed launch modes and local controller measurements. No device identifiers are needed.
#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <string>
#include <string_view>

namespace ghtune {
enum class Preset { Game, Automatic, Performance, Balanced, Quality, Compact };
inline constexpr const char* ids[]{"game","auto","performance","balanced","quality","compact"};
inline Preset Parse(std::string_view id) {
    for (int i=0;i<6;++i) if (id==ids[i]) return static_cast<Preset>(i);
    return Preset::Game;
}
struct Mode { int w, h; };
inline constexpr Mode modes[]{{1280,720},{1600,900},{1920,1080}};

// A zero extent leaves the actual guest window, software drawable and
// pointer at their native size. Only explicit smaller presets reduce detail.
inline constexpr Mode MesaMode(Preset preset) {
    switch (preset) {
    case Preset::Performance: return {384,216};
    case Preset::Balanced: return {640,360};
    case Preset::Quality: return {960,540};
    case Preset::Compact: return {480,270};
    default: return {};
    }
}

// A locally supplied -w or -h wins even if a preset was saved earlier.
inline bool ExplicitSize(std::wstring_view args) {
    size_t start=0;
    while (start<args.size()) {
        start=args.find_first_not_of(L" \t\r\n",start);
        if (start==args.npos) break;
        const size_t end=args.find_first_of(L" \t\r\n",start);
        auto word=args.substr(start,end-start);
        if (word.size()>=2 && word.front()==L'"' && word.back()==L'"') word=word.substr(1,word.size()-2);
        for (auto flag : {std::wstring_view(L"-w"),std::wstring_view(L"-h"),std::wstring_view(L"-width"),std::wstring_view(L"-height")}) {
            if (word.size()!=flag.size()) continue;
            if (std::equal(word.begin(),word.end(),flag.begin(),[](wchar_t a,wchar_t b){
                return (a>=L'A' && a<=L'Z' ? a+32 : a)==b;
            })) return true;
        }
        if (end==args.npos) break;
        start=end;
    }
    return false;
}
inline Mode Resolve(Preset preset, std::string_view engine, bool autoSupported, unsigned w,unsigned h) {
    if ((engine!="goldsrc" && engine!="source") || preset==Preset::Game || preset==Preset::Compact ||
        (preset==Preset::Automatic && !autoSupported)) return {};
    int max=preset==Preset::Performance ? 0 : preset==Preset::Balanced ? 1 : 2;
    // Stay within the supported display sizes even on a lower-resolution output.
    for (int i=max;i>=0;--i) if (unsigned(modes[i].w)<=w && unsigned(modes[i].h)<=h) return modes[i];
    return {};
}

struct Sample { int lx{},ly{},rx{},ry{}; uint64_t at{}; bool connected{}; };
struct Deadzones { int move{},look{}; };
enum class Stage { Idle, Rest, Ready, Interrupted, Moved };
class Calibration {
public:
    Stage stage=Stage::Idle;
    Deadzones peak{};
    void Begin(uint64_t now) { *this={}; stage=Stage::Rest; start=now; last=now; }
    void Tick(Sample p,uint64_t now) {
        if (stage!=Stage::Rest) return;
        if (!p.connected || now<p.at || now-p.at>350 || now-last>350) { stage=Stage::Interrupted; return; }
        if (p.at<=last) return; // repeated UI frames are not new controller readings
        last=p.at;
        const int left=(std::max)(std::abs(p.lx),std::abs(p.ly));
        const int right=int(std::ceil(std::hypot(double(p.rx),double(p.ry))));
        if ((std::max)(left,right)>9830) { stage=Stage::Moved; return; }
        peak.move=(std::max)(peak.move,left);
        peak.look=(std::max)(peak.look,right);
        if (++samples>=25 && last-start>=2000) stage=Stage::Ready;
    }
    Deadzones Recommendation() const {
        // Round upward in whole percentage points and leave 2% for normal variation.
        const auto margin=[](int n){return ((n*100+32766)/32767+2)*32767/100;};
        return {margin(peak.move),margin(peak.look)};
    }
    unsigned Elapsed(uint64_t at) const { return unsigned((std::min)(uint64_t(2000),at>start ? at-start : 0)); }
private:
    uint64_t start{},last{};
    unsigned samples{};
};
}
