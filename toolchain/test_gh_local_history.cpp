#include "gh_local_history.h"
#include "gh_save_points.h"
#include <cassert>
#include <iostream>

static auto Bytes(const std::string& s) {
    return std::span(reinterpret_cast<const uint8_t*>(s.data()),s.size());
}
static std::string Fixture(const std::vector<std::string>& names) {
    std::string image="NXS1"; ghsaves::U32(image,70); ghsaves::U32(image,uint32_t(names.size()));
    for (const auto& name : names) {
        ghsaves::U32(image,uint32_t(name.size())); ghsaves::U32(image,1); image+=name; image+="X";
    }
    ghsaves::U32(image,ghzip::Crc32(Bytes(image).data(),image.size()));
    return image;
}
int main() {
    assert(ghhistory::LocalKey(L"D:/Games/Local.exe")==ghhistory::LocalKey(L"d:\\games\\local.exe"));
    assert(ghhistory::LocalKey(L"first.exe")!=ghhistory::LocalKey(L"second.exe"));
    const auto key=ghhistory::LocalKey(L"fixture.exe");
    auto local=ghhistory::Decode(Bytes(ghhistory::Encode({{0,{},key}})));
    assert(local.size()==1 && local[0].localKey==key);
    std::vector<ghhistory::Row> rows;
    for (uint32_t i=1;i<=30;++i) {
        ghsession::Result r;
        r.recordedAtSeconds=i; r.shareArmed=true; r.phase=ghsession::Phase::FramePresented;
        if (i%2) { r.outcome=ghsession::Outcome::ErrorExit; r.exitCode=42; r.hasExitCode=true; }
        ghhistory::Begin(rows,{i,r});
    }
    assert(rows.size()==24);
    auto image=ghhistory::Encode(rows);
    auto read=ghhistory::Decode(Bytes(image));
    assert(read.size()==24 && read.front().app==7 && read.back().app==30);
    assert(!read.front().result.shareArmed && read.front().result.exitCode==42);
    assert(read.back().result.outcome==ghsession::Outcome::Interrupted &&
           read.back().result.phase==ghsession::Phase::FramePresented && !read.back().result.hasExitCode);
    assert(ghhistory::Decode(Bytes(image).first(image.size()-1)).empty());
    image[5]^=16;
    assert(ghhistory::Decode(Bytes(image)).empty());

    std::vector<ghsaves::Entry> slots;
    auto valid=Fixture({"autosave.sav","slot2.SAV"});
    assert(ghsaves::OpenPoint(Bytes(valid),70,slots) && slots.size()==2 && slots[1].data[0]=='X');
    assert(!ghsaves::OpenPoint(Bytes(valid),220,slots));
    for (const auto* name : {"../x.sav","..\\x.sav","C:outside.sav","sub/slot.sav","cfg.ini","CON.sav","CONOUT$.sav","lpt\xc2\xb2.sav","a.sav:stream"}) {
        assert(!ghsaves::OpenPoint(Bytes(Fixture({name})),70,slots));
    }
    assert(!ghsaves::OpenPoint(Bytes(Fixture({"slot.sav","SLOT.sav"})),70,slots));
    valid[13]^=1; assert(!ghsaves::OpenPoint(Bytes(valid),70,slots));
    std::cout << "Local launch history, interruption and save point validation passed\n";
}
