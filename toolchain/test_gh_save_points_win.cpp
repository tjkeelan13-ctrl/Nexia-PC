// Run on Windows with a new empty temporary directory as the only argument.
#define NOMINMAX
#include "gh_save_points_io.h"
#include <cassert>
#include <iostream>

int wmain(int argc,wchar_t** argv) {
    using namespace ghsaves;
    if (argc!=2) return 2;
    const std::wstring base=argv[1], local=base+L"\\local",dev=base+L"\\dev";
    const auto root=dev+L"\\gh_games", game=root+L"\\Half-Life", campaign=game+L"\\valve",live=campaign+L"\\SAVE";
    for (const auto& p : {local,dev,root,game,campaign}) assert(CreateDirectoryW(p.c_str(),nullptr));
    const auto put=[](const std::wstring& p,const std::string& s){ assert(Atomic(p,Bytes(s))); };
    const auto get=[](const std::wstring& p){ std::string s; assert(Read(p,128,s)); return s; };
    auto target=Managed(70,game+L"\\hl.exe",local,dev);
    assert(target.app==70 && !Managed(70,root+L"\\..\\outside\\hl.exe",local,dev).app);
    assert(!Managed(999,game+L"\\hl.exe",local,dev).app && !Managed(70,dev+L"\\hl.exe",local,dev).app);
    put(game+L"\\steam_appid.txt","220\n");
    { Store s; assert(!s.Bind(local,target,false)); }
    put(game+L"\\steam_appid.txt","70\r\n");
    { Store s; assert(s.Bind(local,target,false) && s.Capture(70)==Status::Empty && !s.liveExists); }
    // Installer-owned apps also support a completed marker without steam_appid.txt.
    assert(DeleteFileW((game+L"\\steam_appid.txt").c_str()));
    put(game+L"\\gh_install.txt","app=70\ncomplete=0\n");
    { Store s; assert(!s.Bind(local,target,true)); }
    put(game+L"\\gh_install.txt","app=70\ncomplete=1\n");
    Store store; assert(store.Bind(local,target,true));
    const auto a=live+L"\\quick.sav", b=live+L"\\extra.sav", other=live+L"\\unrelated.cfg";
    put(a,"A"); put(other,"ignore");
    assert(store.Capture(70)==Status::Saved); auto first=store.Points().at(0);
    assert(store.Capture(70)==Status::Same && store.Points().size()==1);
    put(a,"B"); put(b,"extra");
    assert(store.Apply(70,first,false)==Status::Restored);
    assert(get(a)=="A" && get(b)=="extra" && get(other)=="ignore");
    auto safety=store.Points().at(0); assert(safety!=first);
    assert(store.Apply(70,safety,false)==Status::Restored && get(a)=="B");
    // An unfinished cross-slot write resumes from the durable source on reopen.
    auto lock=Open(a,GENERIC_READ,FILE_SHARE_READ,OPEN_EXISTING); assert(lock);
    assert(store.Apply(70,first,false)==Status::Interrupted);
    assert(store.Recover(70)==Status::Interrupted); lock.reset();
    const auto replaced=root+L"\\Other copy";
    assert(CreateDirectoryW(replaced.c_str(),nullptr) && CreateDirectoryW((replaced+L"\\valve").c_str(),nullptr));
    put(replaced+L"\\steam_appid.txt","70");
    {
        Store copy; assert(copy.Bind(local,Managed(70,replaced+L"\\hl.exe",local,dev),true));
        assert(copy.Recover(70)==Status::Changed);
        assert(GetFileAttributesW((copy.live+L"\\quick.sav").c_str())==INVALID_FILE_ATTRIBUTES);
    }
    { Store reopened; assert(reopened.Bind(local,target,true)); assert(reopened.Recover(70)==Status::Restored); }
    assert(get(a)=="A" && store.Recover(70)==Status::Same);
    for (int i=0;i<8;++i) { put(a,std::to_string(i)); assert(store.Capture(70)==Status::Saved); }
    assert(store.Points().size()==4 && store.Apply(70,first,false)==Status::InvalidPoint);
    const auto outside=base+L"\\outside"; put(outside,"fixture");
    assert(CreateHardLinkW((live+L"\\linked.sav").c_str(),outside.c_str(),nullptr));
    assert(store.Capture(70)==Status::Unavailable && !Atomic(live+L"\\linked.sav",Bytes("change")));
    assert(DeleteFileW((live+L"\\linked.sav").c_str()) && get(outside)=="fixture");
    std::cout << "Windows save snapshots, restore recovery, rotation and link isolation passed\n";
}
