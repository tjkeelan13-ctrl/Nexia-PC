# Test the local game-pixel readback path

This host fixture runs Nexia’s `GhSnapMaybe` screenshot function against five synthetic D3D11 textures. It checks every pixel in four output bitmaps, including vertical orientation, downsampling and BGR channel order. The fifth texture checks how the hook handles a 10-bit format. The script extracts the function from the current checkout into a temporary build directory and removes the directory after the run.

| Input texture at 960 × 540 | Expected output |
|---|---|
| RGBA8 UNORM, BGRA8 UNORM, RGBA8 UNORM sRGB, BGRA8 UNORM sRGB | A 480 × 270, 24-bit BMP for each texture, with all 518,400 output pixels matching their source samples across four captures |
| RGB10A2 UNORM | The hook consumes the local request and produces no BMP |

## Run on Windows

From an **x64 Native Tools Command Prompt for Visual Studio**, use Python 3 and the Windows SDK with the C++/WinRT headers.

```bat
py -3 toolchain/research/discord-capture/run.py
```

## Run on Linux

Use Python 3, `clang-cl`, LLD, Wine with D3D11 support and a graphics session. The runner uses the repository’s `toolchain/xwin-sdk` layout, including the CRT, Windows SDK and C++/WinRT headers. Set `WINE` to select a Wine executable. Pass `--sdk PATH` or `--sdk-version VERSION` if your cross-compilation SDK is elsewhere or uses a different version.

```sh
python3 toolchain/research/discord-capture/run.py
```

A headless host with Mesa and Xvfb can run the same check with a software graphics session.

```sh
LIBGL_ALWAYS_SOFTWARE=1 xvfb-run -a python3 toolchain/research/discord-capture/run.py
```

The expected last line is `PASS: 518400 synthetic D3D11 screenshot pixels matched. RGB10 produced no BMP.` Exit status 77 means a D3D11 device was unavailable. The program attempts the default adapter, then WARP.

## What the result covers

The hook copies a full texture to staging memory, maps it synchronously and writes a small BMP on request. The fixture uses synthetic textures and local files. It exercises pixel readback. Xbox presentation, guide visibility, live frame rates, video encoding and Discord delivery still require separate tests. A short host run with four captures provides no performance estimate for streaming.

In the current launcher, `GfxPresent` calls this hook after copying the wrapped guest D3D12 target and before `OverlayBlit` and the software cursor. The direct D3D11 guest paths and the native D3D12 diagnostic blit skip the hook. The host test invokes it directly and therefore does not verify those Xbox call sites.
