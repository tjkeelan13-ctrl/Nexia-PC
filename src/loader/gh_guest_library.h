// File candidates for a guest load. Windows treats dependencies of a module
// loaded with LOAD_WITH_ALTERED_SEARCH_PATH as relative to that module first.
#pragma once
#include <string>
#include <string_view>

namespace ghlibpath {
inline bool Absolute(const std::wstring& name)
{
    return (name.size() >= 2 && name[1] == L':') || name.rfind(L"\\\\", 0) == 0;
}

template<class GetDllDir, class IsFile>
std::wstring Resolve(const std::wstring& name, const std::wstring& exeDir,
                     std::wstring_view importerDir, std::wstring_view libraryDir,
                     GetDllDir getDllDir, IsFile isFile)
{
    if (Absolute(name)) return name;
    const bool bare = !name.empty() && name.find_first_of(L"\\/:") == std::wstring::npos;
    // LoadLibrary appends .dll when a bare name omits the extension. Probe
    // with the same spelling before choosing which directory to give Windows.
    const auto file = bare && name.find(L'.') == std::wstring::npos ? name + L".dll" : name;
    if (bare && !importerDir.empty() && importerDir != exeDir) {
        auto sibling = std::wstring(importerDir) + file;
        if (isFile(sibling)) return sibling;
    }
    // The publisher ships both architectures in the same tree. A bare
    // request must not pick a legacy root/bin copy ahead of the title's
    // native directory. Explicit paths and importer-local dependencies win.
    if (bare && !exeDir.empty() && !libraryDir.empty()) {
        auto candidate = exeDir + std::wstring(libraryDir) + file;
        if (isFile(candidate)) return candidate;
    }
    auto ordinary = exeDir + file;
    if (isFile(ordinary)) return ordinary;
    auto hint = getDllDir();
    if (!hint.empty() && isFile(hint + file)) return hint + file;
    return ordinary;
}
}
