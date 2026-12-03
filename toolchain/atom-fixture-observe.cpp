#include "gh_window_properties.h"
#include <cstdio>

static const HWND window = reinterpret_cast<HWND>(static_cast<UINT_PTR>(0x417));
static ghwndprops::Store store;

static void Run(bool afterLoadingUser32) {
    using Wide = ghwndprops::Beds<wchar_t,window,store>;
    SetLastError(0);
    const ATOM atom = GlobalAddAtomW(L"NexiaWindowFixture");
    const auto addedError = GetLastError();
    wchar_t name[256]{};
    SetLastError(0);
    const auto characters = atom ? GlobalGetAtomNameW(atom,name,256) : 0;
    const auto nameError = GetLastError();
    int local = 20;
    SetLastError(0);
    const wchar_t* key = reinterpret_cast<const wchar_t*>(static_cast<UINT_PTR>(atom));
    const auto set = Wide::Set(window,key,&local);
    const auto setError = GetLastError();
    std::printf("Loaded USER32 %d, global registration %u with error %lu, name characters %u with error %lu, fixture Set %d with error %lu\n",
                afterLoadingUser32, unsigned(atom), addedError, characters, nameError, set, setError);
    if (atom) GlobalDeleteAtom(atom);
}
int main(){
    Run(false);
    auto lib=LoadLibraryW(L"user32.dll");
    Run(lib!=nullptr);
    if (lib) FreeLibrary(lib);
}
