// A bounded, local archive contains only direct campaign .sav slots. The
// checksum covers filenames and payloads before any file is restored.
#pragma once
#include <cstring>
#include "gh_zip.h"
#include <set>
#include <span>
#include <string>
#include <vector>

namespace ghsaves {
constexpr size_t MaxSlots = 256, MaxFile = 32u << 20, MaxPoint = 96u << 20;
inline bool Slot(std::string_view name) {
    if (name.size() <= 4 || name.size() > 200 || name.find_first_of("/\\") != name.npos) return false;
    const auto ascii = [](char c) { return c >= 'A' && c <= 'Z' ? char(c + ('a'-'A')) : c; };
    if (name[name.size()-4]!='.' || ascii(name[name.size()-3])!='s' ||
        ascii(name[name.size()-2])!='a' || ascii(name.back())!='v') return false;
    // Windows also treats superscript digits as DOS device suffixes.
    std::string stem(name.substr(0,name.find('.')));
    for (auto& c : stem) c=ascii(c);
    if (stem=="conin$" || stem=="conout$") return false;
    if ((stem.starts_with("com") || stem.starts_with("lpt")) &&
        (stem.substr(3)=="\xc2\xb9" || stem.substr(3)=="\xc2\xb2" || stem.substr(3)=="\xc2\xb3")) return false;
    std::string safe;
    return ghzip::SafeName(std::string(name),safe) && safe == name;
}
inline void U32(std::string& data, uint32_t n) {
    for (unsigned i=0; i<32; i+=8) data += char(n>>i);
}
struct Entry { std::string name; std::span<const uint8_t> data; };
inline bool OpenPoint(std::span<const uint8_t> bytes, uint32_t app, std::vector<Entry>& slots) {
    slots.clear();
    if (bytes.size()<16 || bytes.size()>MaxPoint || std::memcmp(bytes.data(),"NXS1",4) ||
        ghzip::Rd32(bytes.data()+4)!=app ||
        ghzip::Crc32(bytes.data(),bytes.size()-4)!=ghzip::Rd32(bytes.data()+bytes.size()-4)) return false;
    const auto count=ghzip::Rd32(bytes.data()+8);
    if (count>MaxSlots) return false;
    size_t pos=12, end=bytes.size()-4;
    std::set<std::string> seen;
    for (uint32_t i=0;i<count;++i) {
        if (end-pos<8) return false;
        const auto n=ghzip::Rd32(bytes.data()+pos), size=ghzip::Rd32(bytes.data()+pos+4);
        pos+=8;
        if (n>200 || n>end-pos || size>MaxFile || size>end-pos-n) return false;
        std::string name(reinterpret_cast<const char*>(bytes.data()+pos),n);
        if (!Slot(name)) return false;
        auto key=name;
        for (auto& c:key) if (c>='A' && c<='Z') c+=32;
        if (!seen.insert(key).second) return false;
        pos+=n;
        slots.push_back({std::move(name),bytes.subspan(pos,size)});
        pos+=size;
    }
    return pos==end;
}
}
