# This branch runs only against the generated fixture on a disposable Windows runner.
from pathlib import Path
p = Path("src/loader/gh_console_signin.h")
s = p.read_text()
for token in ("return false;", "return Result::Unavailable;"):
    value = token[len("return "):-1]
    s = s.replace(token, 'return (std::fprintf(stderr,"fixture stop line=%d win32=%lu\\n",__LINE__, GetLastError()), '+value+');')
s = s.replace('return valid && hasUser && hasPackage;', 'std::fprintf(stderr, "fixture private descriptor valid=%d expectedUser=%d expectedPackage=%d\\n", valid, hasUser, hasPackage); return valid && hasUser && hasPackage;')
s = s.replace('} catch (...) {}\n    });', '} catch (const winrt::hresult_error& e) { std::fprintf(stderr, "fixture protect hresult=%lx\\n", static_cast<unsigned long>(e.code())); } catch (...) { std::fputs("fixture protect exception\\n", stderr); }\n    });')
s = s.replace('return ok;\n}', 'std::fprintf(stderr,"fixture transform complete=%d\\n",ok); return ok;\n}')
s = s.replace('            remove(temp);', '            std::fprintf(stderr, "fixture publication native=%lu file-attribute=%lu\\n", GetLastError(), GetFileAttributesW(saved.c_str()));\n            remove(temp);')
# Capture errno before any diagnostic Win32 operation can change it.
s = s.replace('std::fprintf(stderr, "fixture publication native=%lu file-attribute=%lu\\n", GetLastError(), GetFileAttributesW(saved.c_str()));', 'const DWORD publishError = GetLastError(); std::fprintf(stderr, "fixture publication native=%lu\\n", publishError);')
for step in ('auto source =', 'auto op =', 'Wipe original', 'Wipe result', 'const size_t length = result.', 'output.assign(', 'ok = true;', 'if (!Mark(receipt) || !access.'):
    i = s.find(step)
    if i >= 0:
        s = s[:i] + 'std::fputs("synthetic WinRT step=' + step.replace('"', '') + '\\n",stderr); ' + s[i:]
s = s.replace('try { if (buffer && buffer.Length()) SecureZeroMemory(buffer.data(), buffer.Length()); }', 'try { std::fputs("synthetic WinRT releasing buffer\\n",stderr); if (buffer && buffer.Length()) SecureZeroMemory(buffer.data(), buffer.Length()); std::fputs("synthetic WinRT buffer released\\n",stderr); }')
p.write_text(s)
