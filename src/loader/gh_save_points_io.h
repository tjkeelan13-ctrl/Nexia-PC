// Managed install folders are held open without delete sharing for the entire
// operation. Untrusted names never become paths until validated by the codec.
#pragma once
#include "gh_save_points.h"
#include <windows.h>
#include <charconv>
#include <atomic>
#include <algorithm>
#include <memory>
#include <mutex>
#include <set>

namespace ghsaves {
struct Game { uint32_t app; const wchar_t* campaign; const wchar_t* name; };
inline constexpr Game Games[] = {
#include "../../corpus/titles/campaign-saves.inc"
};
inline const Game* Profile(uint32_t app) {
    for (const auto& g : Games) if (g.app == app) return &g;
    return nullptr;
}
struct Closer { void operator()(void* h) const { CloseHandle(h); } };
using Handle = std::unique_ptr<void,Closer>;
inline Handle Open(const std::wstring& p, DWORD mode, DWORD sharing, DWORD how, DWORD flags=0) {
    HANDLE h=CreateFileW(p.c_str(),mode,sharing,nullptr,how,flags|FILE_FLAG_OPEN_REPARSE_POINT,nullptr);
    return Handle(h==INVALID_HANDLE_VALUE ? nullptr : h);
}
inline bool Plain(HANDLE h, bool directory) {
    FILE_ATTRIBUTE_TAG_INFO at{}; FILE_STANDARD_INFO st{};
    return GetFileInformationByHandleEx(h,FileAttributeTagInfo,&at,sizeof(at)) &&
        !(at.FileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) &&
        GetFileInformationByHandleEx(h,FileStandardInfo,&st,sizeof(st)) && !st.DeletePending &&
        bool(st.Directory)==directory && (directory || st.NumberOfLinks==1);
}
inline bool Missing(DWORD e) { return e==ERROR_PATH_NOT_FOUND || e==ERROR_FILE_NOT_FOUND; }
inline std::wstring Trim(std::wstring s) {
    while (s.size()>3 && s.back()==L'\\') s.pop_back();
    return s;
}
inline bool Pin(std::vector<Handle>& handles,const std::wstring& path,bool create=false) {
    if (create && !CreateDirectoryW(path.c_str(),nullptr) && GetLastError()!=ERROR_ALREADY_EXISTS) return false;
    auto dir=Open(path,FILE_READ_ATTRIBUTES,FILE_SHARE_READ|FILE_SHARE_WRITE,OPEN_EXISTING,FILE_FLAG_BACKUP_SEMANTICS);
    if (!dir || !Plain(dir.get(),true)) return false;
    handles.push_back(std::move(dir)); return true;
}
inline bool Read(const std::wstring& path, size_t limit, std::string& data) {
    auto f=Open(path,GENERIC_READ,FILE_SHARE_READ,OPEN_EXISTING);
    LARGE_INTEGER size{};
    if (!f || !Plain(f.get(),false) || !GetFileSizeEx(f.get(),&size) || size.QuadPart<0 || uint64_t(size.QuadPart)>limit) return false;
    data.resize(size_t(size.QuadPart)); DWORD n=0;
    return data.empty() || (ReadFile(f.get(),data.data(),DWORD(data.size()),&n,nullptr) && n==data.size());
}
inline bool Atomic(const std::wstring& path, std::span<const uint8_t> data, const std::wstring& stage = {}) {
    // Never write through a link even if a stale staging file is present. A
    // path-based rename changes the directory entry, never its target.
    auto check=Open(path,FILE_READ_ATTRIBUTES,FILE_SHARE_READ|FILE_SHARE_WRITE|FILE_SHARE_DELETE,OPEN_EXISTING);
    if (check ? !Plain(check.get(),false) : !Missing(GetLastError())) return false;
    check.reset();
    static std::atomic<uint64_t> serial{0};
    auto temp=stage.empty() ? path+L".nexia-"+std::to_wstring(GetCurrentProcessId())+L"-"+
        std::to_wstring(GetTickCount64())+L"-"+std::to_wstring(++serial)+L".tmp" : stage;
    auto f=Open(temp,GENERIC_WRITE,0,stage.empty() ? CREATE_NEW : OPEN_ALWAYS);
    DWORD n=0;
    if (!f || !Plain(f.get(),false)) return false;
    const bool ok=SetEndOfFile(f.get()) && (data.empty() ||
        (WriteFile(f.get(),data.data(),DWORD(data.size()),&n,nullptr) && n==data.size())) && FlushFileBuffers(f.get());
    f.reset();
    if (ok && MoveFileExW(temp.c_str(),path.c_str(),MOVEFILE_REPLACE_EXISTING|MOVEFILE_WRITE_THROUGH)) return true;
    DeleteFileW(temp.c_str()); return false;
}
inline auto Bytes(const std::string& s) { return std::span(reinterpret_cast<const uint8_t*>(s.data()),s.size()); }
inline uint64_t Now() {
    FILETIME t{}; GetSystemTimeAsFileTime(&t);
    return (uint64_t(t.dwHighDateTime)<<32)|t.dwLowDateTime;
}
inline std::wstring WidenName(const std::string& s) {
    int count=MultiByteToWideChar(CP_UTF8,MB_ERR_INVALID_CHARS,s.data(),int(s.size()),nullptr,0);
    std::wstring w(count,L'\0');
    if (count) MultiByteToWideChar(CP_UTF8,MB_ERR_INVALID_CHARS,s.data(),int(s.size()),w.data(),count);
    return w;
}
inline std::string NarrowName(const std::wstring& s) {
    int count=WideCharToMultiByte(CP_UTF8,WC_ERR_INVALID_CHARS,s.data(),int(s.size()),nullptr,0,nullptr,nullptr);
    std::string n(count,'\0');
    if (count) WideCharToMultiByte(CP_UTF8,WC_ERR_INVALID_CHARS,s.data(),int(s.size()),n.data(),count,nullptr,nullptr);
    return n;
}
struct FindCloseHandle { void operator()(void* h) const { FindClose(h); } };
template<class Callback> bool Each(const std::wstring& pattern,Callback accept) {
    WIN32_FIND_DATAW fd{}; HANDLE h=FindFirstFileW(pattern.c_str(),&fd);
    if (h==INVALID_HANDLE_VALUE) return GetLastError()==ERROR_FILE_NOT_FOUND;
    std::unique_ptr<void,FindCloseHandle> found(h);
    do { if (!accept(fd)) return false; } while (FindNextFileW(h,&fd));
    return GetLastError()==ERROR_NO_MORE_FILES;
}
struct Target {
    uint32_t app; std::wstring anchor, parent, folder, campaign;
};
inline Target Managed(uint32_t app, const std::wstring& guest, const std::wstring& local,const std::wstring& dev) {
    const auto* profile=Profile(app);
    if (!profile) return {};
    for (const auto& pair : {std::pair{Trim(dev),std::wstring(L"gh_games")},std::pair{Trim(local),std::wstring(L"game")}}) {
        const auto prefix=pair.first+L"\\"+pair.second+L"\\";
        if (_wcsnicmp(guest.c_str(),prefix.c_str(),prefix.size())) continue;
        const auto end=guest.find(L'\\',prefix.size());
        if (end==guest.npos) continue;
        auto name=guest.substr(prefix.size(),end-prefix.size());
        auto encoded=NarrowName(name); std::string safe;
        if (name.empty() || encoded.empty() || encoded.find_first_of("/\\")!=encoded.npos ||
            !ghzip::SafeName(encoded,safe) || safe!=encoded) continue;
        // These profiles launch from the install root. Do not follow arbitrary
        // nested executable overrides or paths carrying parent components.
        const auto exe=guest.substr(end+1);
        if (exe.empty() || exe.find_first_of(L"/\\:")!=exe.npos || exe==L".." || exe==L".") continue;
        return {app,pair.first,pair.second,std::move(name),profile->campaign};
    }
    return {};
}
inline bool HasFileAppId(const std::wstring& game,uint32_t app) {
    std::string contents;
    // Current downloads may have only Nexia's completed install marker.
    // A partial or conflicting marker excludes an install being repaired.
    const auto marker=game+L"\\gh_install.txt";
    if (GetFileAttributesW(marker.c_str())!=INVALID_FILE_ATTRIBUTES)
        return Read(marker,128,contents) && contents=="app="+std::to_string(app)+"\ncomplete=1\n";
    if (!Missing(GetLastError()) || !Read(game+L"\\steam_appid.txt",4096,contents)) return false;
    std::string_view id(contents);
    if (id.starts_with("\xef\xbb\xbf")) id.remove_prefix(3);
    const auto start=id.find_first_not_of(" \t\r\n");
    if (start==id.npos) return false;
    id=id.substr(start,id.find_last_not_of(" \t\r\n")-start+1);
    uint32_t value=0;
    const auto result=std::from_chars(id.data(),id.data()+id.size(),value);
    return result.ec==std::errc{} && result.ptr==id.data()+id.size() && value==app;
}
enum class Status { Saved, Same, Empty, Restored, Unavailable, Changed, InvalidPoint, Interrupted };
struct Store {
    std::wstring meta, live; std::string installIdentity; std::vector<Handle> held;
    bool privateReady=false, liveExists=false;
    bool Bind(const std::wstring& local,const Target& t,bool forRestore) {
        if (!t.app || !Pin(held,Trim(local))) return false;
        const auto root=Trim(local)+L"\\NexiaSaveBackups";
        meta=root+L"\\"+std::to_wstring(t.app);
        if (!Pin(held,root,true) || !Pin(held,meta,true)) return false;
        privateReady=true;
        if (!Pin(held,t.anchor) || !Pin(held,t.anchor+L"\\"+t.parent)) return false;
        const auto game=t.anchor+L"\\"+t.parent+L"\\"+t.folder;
        if (!Pin(held,game) || !HasFileAppId(game,t.app)) return false;
        BY_HANDLE_FILE_INFORMATION identity{};
        if (!GetFileInformationByHandle(held.back().get(),&identity)) return false;
        // A partially restored installation can be removed or replaced while
        // this app is closed. Never replay its transaction onto another copy.
        installIdentity=std::to_string(identity.dwVolumeSerialNumber)+"-"+
            std::to_string((uint64_t(identity.nFileIndexHigh)<<32)|identity.nFileIndexLow)+"-"+
            std::to_string((uint64_t(identity.ftCreationTime.dwHighDateTime)<<32)|identity.ftCreationTime.dwLowDateTime);
        if (!Pin(held,game+L"\\"+t.campaign)) return false;
        live=game+L"\\"+t.campaign+L"\\SAVE";
        if (GetFileAttributesW(live.c_str())==INVALID_FILE_ATTRIBUTES && Missing(GetLastError()) && !forRestore)
            return true;
        liveExists=Pin(held,live,forRestore);
        return liveExists;
    }
    std::wstring Point(uint64_t stamp) const { return meta+L"\\"+std::to_wstring(stamp)+L".nxb"; }
    std::vector<uint64_t> Points() const {
        std::vector<uint64_t> ids;
        Each(meta+L"\\*.nxb",[&](const WIN32_FIND_DATAW& fd) {
            if (fd.dwFileAttributes & (FILE_ATTRIBUTE_DIRECTORY|FILE_ATTRIBUTE_REPARSE_POINT)) return true;
            const auto name=NarrowName(fd.cFileName);
            uint64_t stamp=0; auto r=std::from_chars(name.data(),name.data()+name.size(),stamp);
            if (r.ec==std::errc{} && stamp && std::string_view(r.ptr,name.data()+name.size()-r.ptr)==".nxb" &&
                std::to_string(stamp)+".nxb"==name) ids.push_back(stamp);
            return ids.size()<4096;
        });
        std::sort(ids.rbegin(),ids.rend()); return ids;
    }
    bool Matches(uint64_t id,const std::string& contents) const {
        auto file=Open(Point(id),GENERIC_READ,FILE_SHARE_READ,OPEN_EXISTING);
        LARGE_INTEGER size{};
        if (!file || !Plain(file.get(),false) || !GetFileSizeEx(file.get(),&size) ||
            size.QuadPart!=static_cast<int64_t>(contents.size())) return false;
        std::array<char,65536> buffer{};
        for (size_t offset=0; offset<contents.size();) {
            const DWORD expected=DWORD((std::min)(buffer.size(),contents.size()-offset));
            DWORD count=0;
            if (!ReadFile(file.get(),buffer.data(),expected,&count,nullptr) || count!=expected ||
                std::memcmp(buffer.data(),contents.data()+offset,count)) return false;
            offset+=count;
        }
        return true;
    }
    Status Capture(uint32_t app,uint64_t protect=0,uint64_t* point=nullptr) const {
        if (!liveExists) return Status::Empty;
        std::vector<std::string> names;
        if (!Each(live+L"\\*.sav",[&](const WIN32_FIND_DATAW& fd) {
            if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) return true;
            if (fd.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) return false;
            auto name=NarrowName(fd.cFileName);
            if (!Slot(name) || names.size()==MaxSlots) return false;
            names.push_back(std::move(name)); return true;
        })) return Status::Unavailable;
        if (names.empty() && !point) return Status::Empty;
        std::sort(names.begin(),names.end());
        std::string image="NXS1"; U32(image,app); U32(image,uint32_t(names.size()));
        for (const auto& name:names) {
            std::string bytes;
            if (!Read(live+L"\\"+WidenName(name),MaxFile,bytes) ||
                image.size()+12+bytes.size()+name.size()>MaxPoint) return Status::Unavailable;
            U32(image,uint32_t(name.size())); U32(image,uint32_t(bytes.size()));
            image+=name; image+=bytes;
        }
        U32(image,ghzip::Crc32(Bytes(image).data(),image.size()));
        auto ids=Points();
        // A cleanup failure can leave one extra point. Reclaim it before
        // attempting another commit, so repeated failures never grow storage.
        while (ids.size()>4) {
            auto it=std::find_if(ids.rbegin(),ids.rend(),[&](uint64_t x){return x!=protect;});
            if (it==ids.rend() || !DeleteFileW(Point(*it).c_str())) return Status::Unavailable;
            ids.erase(std::next(it).base());
        }
        if (!ids.empty() && Matches(ids.front(),image)) {
            if (point) *point=ids.front();
            return Status::Same;
        }
        const auto id=(std::max)(Now(),ids.empty() ? uint64_t{1} : ids.front()+1);
        if (!id || !Atomic(Point(id),Bytes(image),meta+L"\\capture.tmp")) return Status::Unavailable;
        if (point) *point=id;
        ids.insert(ids.begin(),id);
        // Keep the selected restore source through safety-copy rotation.
        while (ids.size()>4) {
            auto it=std::find_if(ids.rbegin(),ids.rend(),[&](uint64_t x){return x!=protect && x!=id;});
            if (it==ids.rend() || !DeleteFileW(Point(*it).c_str())) break;
            ids.erase(std::next(it).base());
        }
        return Status::Saved;
    }
    // Restore overlays saved slots. Other save slots and non-save files stay
    // untouched. Persist intent first: a stopped process retries the same
    // validated point before that installation may start a guest.
    Status Apply(uint32_t app,uint64_t id,bool resume) const {
        std::string image; std::vector<Entry> slots;
        if (!Read(Point(id),MaxPoint,image) || !OpenPoint(Bytes(image),app,slots)) return Status::InvalidPoint;
        std::set<std::wstring,decltype([](const std::wstring& a,const std::wstring& b){
            return CompareStringOrdinal(a.data(),int(a.size()),b.data(),int(b.size()),TRUE)==CSTR_LESS_THAN;
        })> unique;
        for (const auto& slot : slots) {
            const auto wide=WidenName(slot.name);
            if (wide.empty() || !unique.insert(wide).second) return Status::InvalidPoint;
        }
        const auto journal=Journal();
        if (!resume) {
            uint64_t safety=0;
            auto s=Capture(app,id,&safety);
            if (s!=Status::Saved && s!=Status::Same) return Status::Unavailable;
            if (!Atomic(journal,Bytes(std::to_string(id)+"\n"+installIdentity),meta+L"\\intent.tmp")) return Status::Unavailable;
        }
        // Staging on the same volume keeps replacements atomic. A single
        // reserved file bounds interrupted writes across every slot/retry.
        std::vector<Handle> stageDir;
        const auto work=live+L"\\NexiaRestoreWork";
        if (!Pin(stageDir,work,true)) return Status::Interrupted;
        for (const auto& entry:slots) {
            const auto name=WidenName(entry.name);
            if (!Atomic(live+L"\\"+name,entry.data,work+L"\\slot.tmp")) return Status::Interrupted;
        }
        stageDir.clear();
        RemoveDirectoryW(work.c_str());
        if (!DeleteFileW(journal.c_str())) return Status::Interrupted;
        return Status::Restored;
    }
    std::wstring Journal() const { return meta+L"\\restore.pending"; }
    Status Recover(uint32_t app) const {
        const auto p=Journal();
        if (GetFileAttributesW(p.c_str())==INVALID_FILE_ATTRIBUTES && Missing(GetLastError())) return Status::Same;
        std::string s; uint64_t id=0;
        if (!Read(p,128,s)) return Status::Interrupted;
        const auto r=std::from_chars(s.data(),s.data()+s.size(),id);
        if (r.ec!=std::errc{} || !id || r.ptr==s.data()+s.size() || *r.ptr!='\n') return Status::Interrupted;
        if (std::string_view(r.ptr+1,s.data()+s.size()-r.ptr-1)!=installIdentity) return Status::Changed;
        return liveExists && Apply(app,id,true)==Status::Restored ? Status::Restored : Status::Interrupted;
    }
};
} // namespace ghsaves
