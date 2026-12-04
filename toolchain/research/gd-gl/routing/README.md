# Selecting the guest OpenGL module

The launcher can return to its dashboard and start a second guest in the same process. It preloads its probe as `opengl32.dll` in `RunGuest` and pins modules used by static imports in `PinGuestModule`. Ordinary guest DLLs have imports that Windows resolves before their initialization routine runs. Loading a second implementation by full path cannot change a call already imported from the first.

These x64 desktop tests build the probe, backend, guest clients and an executable from source. The test basename is `nx_route_api.dll` to avoid interacting with the host's native OpenGL. All drawables, contexts, GL versions and extension values here are test fixtures.

Run these commands from an x64 Visual Studio developer shell.

```powershell
cmake -S . -B build -A x64
cmake --build build --config Release
ctest --test-dir build -C Release --output-on-failure
```

| Test | What it observes |
| --- | --- |
| `collision` | The old guest DLL calls its pinned probe. An explicit handle to another file with the same basename calls the backend. The test prints which implementation a newly loaded second guest DLL receives. Windows does not promise a useful ordering when callers specify an ambiguous basename. |
| `sessions` | Both DLLs use one stable entry module. The default context request fails. Opt-in requires an authorized DC and complete backend exports. A direct GL import and a cached extension address work with the current test context, then become unavailable after release. Teardown refuses a live context. A second title can opt in with its own DC. |
| `executable_imports` | An executable binds its WGL and GL imports before entering main, then follows opt-in, release and backend unload through that same module. |

### Launcher integration requirements

Keep a single package-owned `opengl32.dll` import target. Give the optional backend and its dependencies distinct basenames. Verify all of them come from the intended signed package before binding. Keep default failed-probe diagnostics. Resolve per-title permission before any game startup code, and keep ordinary GDI device contexts separate from registered WGL drawables. The production route needs equivalent coverage for mapped executables, normal DLLs, dynamic loads and function lookups. Static core GL exports and extensions returned by `wglGetProcAddress` must both dispatch according to the current context.

Real rendering requires more than the small export set here. Qualify the package dependency chain, complete WGL/core dispatch, owner-thread and multi-context semantics, resize/release, and a swap that reaches the console display. After a guest fault, prevent a second session from activating until contexts and callbacks are drained. If recovery cannot establish that condition, a fresh launcher process provides a clean boundary. These host tests do not exercise Xbox, UWP loading or any game.

[Windows dynamic-link library search order](https://learn.microsoft.com/en-us/windows/win32/dlls/dynamic-link-library-search-order) · [GetModuleHandleW](https://learn.microsoft.com/en-us/windows/win32/api/libloaderapi/nf-libloaderapi-getmodulehandlew) · [LoadPackagedLibrary](https://learn.microsoft.com/en-us/windows/win32/api/winbase/nf-winbase-loadpackagedlibrary)
