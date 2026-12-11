// Guest directory searches share the same path mapping and overlay cursor in both bitnesses.
#pragma once

static BOOL WINAPI Bed_FindNextFileW(HANDLE h, LPWIN32_FIND_DATAW fd){
    bool ours = false;
    BOOL r = ghovl::Next(h, fd, ours);
    return ours ? r : FindNextFileW(h, fd);
}
static BOOL WINAPI Bed_FindClose(HANDLE h){
    bool ours = false;
    BOOL r = ghovl::Close(h, ours);
    return ours ? r : FindClose(h);
}
static HANDLE WINAPI Bed_FindFirstFileW(LPCWSTR pattern, LPWIN32_FIND_DATAW fd){
    if (HANDLE m = GhModOvlFind(pattern, FindExInfoStandard, fd)) return m;
    std::wstring realPat = MapFindPattern(pattern);
    if (GhHideSymbolProbe(realPat)){ SetLastError(ERROR_PATH_NOT_FOUND); return INVALID_HANDLE_VALUE; }
    HANDLE h = FindFirstFileW(realPat.c_str(), fd);           // returns filenames only; no translation needed
    VfsTrace("FindFirstFileW", pattern, realPat);
    return h;
}
static HANDLE WINAPI Bed_FindFirstFileExW(LPCWSTR pattern, FINDEX_INFO_LEVELS level, LPVOID fd,
                                          FINDEX_SEARCH_OPS op, LPVOID filter, DWORD flags){
    if (level == FindExInfoStandard || level == FindExInfoBasic)
        if (HANDLE m = GhModOvlFind(pattern, level, (LPWIN32_FIND_DATAW)fd)) return m;
    std::wstring realPat = MapFindPattern(pattern);
    if (GhHideSymbolProbe(realPat)){ SetLastError(ERROR_PATH_NOT_FOUND); return INVALID_HANDLE_VALUE; }
    HANDLE h = FindFirstFileExW(realPat.c_str(), level, fd, op, filter, flags);
    VfsTrace("FindFirstFileExW", pattern, realPat);
    return h;
}
// The ANSI Find family was a VFS hole. FindFirstFileA / FindFirstFileExA went
// straight to the real kernel32, so a guest enumerating a virtual directory saw
// the host filesystem and nothing of ours -- and no line in the log named the
// call, which is the worse half: the search simply found nothing, silently.
//
// #164 is that shape. Ghost of Tsushima's PlayStation PC SDK runtime loader
// enumerates <ProgramData>\Sony Interactive Entertainment Inc\PSPC_SDK\S22\*
// with FindFirstFileExA to pick a version directory. The W half of the same
// search (libScePad's) was bedded and worked; this one was not.
//
// WIN32_FIND_DATAA and ...W are identical up to cFileName, so the fixed part
// copies straight across and only the two name fields need narrowing. The
// same cursor is passed to the shared Next/Close beds for both encodings.
static void FindDataWtoA(const WIN32_FIND_DATAW& w, LPWIN32_FIND_DATAA a){
    if (!a) return;
    std::memcpy(a, &w, offsetof(WIN32_FIND_DATAW, cFileName));
    a->cFileName[0] = 0; a->cAlternateFileName[0] = 0;
    WideCharToMultiByte(CP_ACP, 0, w.cFileName, -1, a->cFileName, MAX_PATH, nullptr, nullptr);
    WideCharToMultiByte(CP_ACP, 0, w.cAlternateFileName, -1, a->cAlternateFileName, 14, nullptr, nullptr);
}
static HANDLE WINAPI Bed_FindFirstFileA(LPCSTR pattern, LPWIN32_FIND_DATAA fd){
    wchar_t w[1024];
    if (!pattern || !MultiByteToWideChar(CP_ACP,0,pattern,-1,w,1024)) return INVALID_HANDLE_VALUE;
    WIN32_FIND_DATAW wd{};
    HANDLE h = Bed_FindFirstFileW(w, &wd);
    if (h != INVALID_HANDLE_VALUE) FindDataWtoA(wd, fd);
    return h;
}
static HANDLE WINAPI Bed_FindFirstFileExA(LPCSTR pattern, FINDEX_INFO_LEVELS level, LPVOID fd,
                                          FINDEX_SEARCH_OPS op, LPVOID filter, DWORD flags){
    wchar_t w[1024];
    if (!pattern || !MultiByteToWideChar(CP_ACP,0,pattern,-1,w,1024)) return INVALID_HANDLE_VALUE;
    WIN32_FIND_DATAW wd{};
    HANDLE h = Bed_FindFirstFileExW(w, level, &wd, op, filter, flags);
    if (h != INVALID_HANDLE_VALUE) FindDataWtoA(wd, (LPWIN32_FIND_DATAA)fd);
    return h;
}
static BOOL WINAPI Bed_FindNextFileA(HANDLE h, LPWIN32_FIND_DATAA fd){
    bool ours = false;
    WIN32_FIND_DATAW wd{};
    BOOL r = ghovl::Next(h, &wd, ours);
    if (!ours) return FindNextFileA(h, fd);
    if (r) FindDataWtoA(wd, fd);
    return r;
}
