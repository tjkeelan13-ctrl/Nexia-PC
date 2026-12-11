# Steam support

What this covers: how Greenhouse signs in to Steam, lists and downloads the games an account owns, and
answers a running game's Steam calls. Where the code is: `corpus/addons/steam/` (the add-on),
`corpus/downloader/` (the Steam network client), `corpus/shims/steam_api64.cpp` (what a game loads).
How it was found: [steam-multiplayer.md](../writeups/steam-multiplayer.md) · [launcher-and-library.md](../writeups/launcher-and-library.md)

## Install an owned game with the Xbox alone

With Nexia PC installed in Xbox Developer Mode, connect the console to the internet. On first sign-in, approve the Xbox QR code in Steam Mobile. A valid saved sign-in on that console can be reused on later launches. Your desktop PC can be switched off.

1. Open **Ready to install** and select an owned game. Choose **Install** on its game page. Nexia downloads entitled files from Steam’s content servers onto the Xbox.
2. Open the title from **My games**. When required, Nexia fetches missing Steam runtime files from Valve, checks their hashes and reuses the console’s verified copy.
3. For Garry’s Mod, use the **public** build. To try playing with someone on the same network, start a multiplayer game on their laptop and open **Find Multiplayer Game → Local Network** on Xbox. Each player should use their own Steam account with access to the game. Internet server browsing, joining a running session and hosting from Xbox each need a successful two-device test. [Garry’s Mod compatibility](../../COMPATIBILITY.md#hardware-baseline-test-002)

The message **Steam did not confirm the saved account in time** refers to the game runtime. The library downloads through a separate Steam connection. A transient connection failure keeps the saved library available and the launcher retries in the background. If Steam explicitly rejects that saved sign-in, Nexia signs it out and offers a fresh QR code on the console. After the failed game sign-in and any queued installs finish, choose **Sign in again on Xbox** to approve a fresh QR sign-in. Press B to keep your current account. Live multiplayer still needs a working in-game Steam session. [Steam sign-in](sign-in.md) · [Game runtime](in-game.md)

## Ground rules

These are not negotiable and apply to every contribution:

- **No Steamworks SDK.** The repository contains no Steamworks SDK files and no source file includes an
  SDK header. Do not add the SDK, its headers, or files copied from it, and do not send patches that
  need it to build. The network client, the `steam_api64` replacement and the add-on are our own code.
- **No Valve binaries in the repository or in our packages.** Where Valve's own client runtime is needed
  it is downloaded by the console, from Valve's own CDN, and checked against pinned hashes. See
  [runtime-fetch.md](runtime-fetch.md).
- **Your own account, your own games.** The user signs in with their own Steam account. Only apps that
  account owns can be downloaded: Steam hands out a depot key and a manifest request code only to an
  account that owns the depot, and a depot without a key is skipped.
- **Credentials stay on the console.** The sign-in token is written to the app's own `LocalState`
  folder and nowhere else. It is never logged, never written to the repository, and never sent to any
  server other than Steam's. Do not add a diagnostic that prints it.
- **Nothing is mirrored.** Game files, Workshop items and cover art all travel from Steam's servers to
  the console. No Greenhouse server sits in between.

## It is an add-on, not part of the loader

Sign-in, library access and downloads live in the Steam add-on. Nexia integration builds ship the
project-built library add-on inside the signed MSIX. The baseline launcher gets its add-on through Packages.

| Piece | Path | Role |
| --- | --- | --- |
| Add-on ABI | `src/loader/gh_addon_abi.h` | C interface between the loader and any add-on (`GhAddonInit`, `GhHostApi`, `GhAddonApi`) |
| Steam add-on | `corpus/addons/steam/steam_addon.cpp` | Sign-in, owned library, download/verify, Workshop. Builds to `addon.dll` |
| Steam network client | `corpus/downloader/cm_downloader.h`, `cm_workshop.h` | Header-only client (`namespace ghdl`) for Steam's connection-manager (CM) servers and content CDN |
| Decoders | `corpus/downloader/vendor/` | zstd and LZMA decoders (third-party, permissively licensed); deflate comes from zlib at build time |
| QR encoder | `corpus/vendor/qrcodegen/` | Turns the sign-in URL into a module matrix the launcher draws |
| `steam_api64` replacement | `corpus/shims/steam_api64.cpp`, `steam_api64.def` | The DLL a game loads instead of the one it shipped with |
| Engine glue | `corpus/shims/gh_steam_engine.h`, `gh_steam_qr.h` | Loads Valve's client runtime and logs it on (engine build only) |
| Runtime recipe | `corpus/addons/steam-runtime/vendor.json` | Where the console fetches Valve's runtime from, and its hashes |
| 32-bit bridge | `src/loader/x86/gh_x86_beds.h` | Steam answers for 32-bit guests |

Build the add-on with `toolchain/build-addon.sh --steam corpus/addons/steam/steam_addon.cpp OUT.dll`.
It needs a zlib source tree under `toolchain/msix-packaging-src/lib/zlib` (see [../building.md](../building.md)).
Packaging and installing add-ons is covered in [../packages.md](../packages.md).

**Packages → Steam** combines library access, account controls and the game runtime. The experimental MSIX includes the library provider for sign-in, owned games, downloads and Workshop. Installing or repairing the runtime on that same row uses the signed `steam-runtime` repository package. The console fetches Valve files directly from Valve. Existing signed-in accounts and installed games keep their data.

### How the loader talks to the add-on

The loader re-hashes the entry DLL of each repository add-on listed in
`LocalState\gh_packages\installed.json`. In the integration build it can also load the Steam library
add-on from a fixed path inside the signed MSIX when an installed Steam provider has not registered.
Both paths call `GhAddonInit(host, hostAbi, out)`. Both structs are size-prefixed and append-only; test for a
field with `GH_HOST_HAS` / `GH_ADDON_HAS` before using it.

| Add-on function | What the Steam add-on does |
| --- | --- |
| `signIn` | Uses the saved token, or runs the QR flow. See [sign-in.md](sign-in.md) |
| `enumerate` | Returns one `GH_ROW_ACQUIRE` row per owned game, with play time |
| `claims` | Says yes to any row that carries a Steam app id |
| `acquire` | Downloads, resumes or verifies an app (`GH_ACQ_NEW` / `RESUME` / `VERIFY`) |
| `canVerify` | True for installed rows |
| `account`, `signOut` | Account label; sign-out deletes the saved token and the cached library |
| `workshopSync`, `workshopQuery`, `workshopSubscribe` | Workshop items for one app |

The host gives the add-on a logger, progress callbacks, a `signInScreen` that draws the QR code, the
install folder for an app (`installDir`), the branch and skipped depots from the title config
(`steamBranch`, `steamSkipDepots`), and `cancelRequested`.

## Garry’s Mod public build

App 4000 downloads the `public` Steam branch and launches the publisher’s Windows x64 entry, `gmod_win64.exe` in the game root. The older `bin/win64/gmod.exe` entry belongs to the `x86-64` beta. The public branch also lists a separate default Windows executable. Nexia selects the public x64 option so the existing 64-bit server-browser bridge is available. Public-branch startup and multiplayer discovery still need Series X testing. [Publisher’s Steam launch entries](https://steamdb.info/app/4000/config/)

The public executable sits above its `bin/win64` engine, browser and audio libraries. The title config declares that library directory for bare DLL requests. During manual loading, a DLL's own imports also search beside that DLL. An Xbox 0.1.2.36 report reached a frame and then exited with status 1 after invoking an unresolved API. It did not identify that API or prove a DLL search failure caused the exit. [Public Windows depot layout](https://steamdb.info/depot/4002/)

An existing installation without a verified public branch record shows **Install public** on the game page. Selecting it checks the installed files against Steam’s public manifests and reuses matching content. The launcher records completion after the provider succeeds, the install marker is complete and the public executable exists. An interrupted switch can be retried from the same page. The transfer repairs files that Steam ships. Earlier installations have no file ownership inventory, so beta-only files, locally added files and Workshop data outside the public manifests stay in place. The launcher selects the public entry explicitly.

## Counter-Strike launch preparation

The profile for original Counter-Strike (Steam app 10) selects Windows `hl.exe -steam -game cstrike` with the Nexia software renderer and Classic FPS controller profile. A Steam app ID is required to select it. Half-Life (70) and unidentified `hl.exe` launches keep their existing profile. Downloads require the signed-in account’s normal entitlement. This preparation targets startup and the local menu. Engine startup, maps, multiplayer and protected servers have no hardware result for this profile. [Steam launch entries](https://steamdb.info/app/10/config/)

## Two builds of `steam_api64.dll`

The same source builds twice.

| Build | Define | Ships in | Behaviour |
| --- | --- | --- | --- |
| Inert | `GH_SHIM_INERT` | The Greenhouse app package (`guest\steam_api64.dll`) | Every Steam call gets a safe default answer. Never loads Valve's runtime; `gh_steam_engine_init` returns failure at once. Credential helpers are no-ops |
| Engine | (none) | The Steam add-on package | Same surface, plus it can load Valve's client runtime and forward calls to it |

Each Steam game launch re-reads the installed package record, verifies the vendor runtime pins and checks the engine DLL against its recorded SHA-256. This also applies when launching from Home or retrying a game. A required runtime opens a controller prompt with **A Open Steam package** and **B Back**. Select the Steam row to install or repair. Successful installation returns to Play for another verification. A game without a declared runtime requirement also offers **X Play without runtime**. Local custom games have their own launch path.

The launcher loads the verified engine on the first applicable Play. Process-wide DLLs can outlive a guest. When an install changes an already loaded runtime, the prompt offers to restart Nexia PC and retry the selected game. A timed-out game-runtime sign-in offers a restart and retry. Games without a hard runtime requirement can continue offline. If the existing login finishes while the dialog is open, Play resumes. Development builds can also use a shim under `LocalState\ovl\`.

Exports that are not hand-written are aliased in `steam_api64.def` to one stub that returns zero, so a
game importing a function we have not implemented still loads.

## Data flow

```
 sign-in     add-on --CM (TCP, encrypted)--> Steam          token -> LocalState\gh_cred.txt
 library     add-on --Player.GetOwnedGames--> Steam          list  -> LocalState\gh_owned.txt
 art         launcher --HTTPS by app id--> Steam store CDN   cache on the console
 download    add-on --CM: keys, manifest codes--> Steam
             add-on --HTTP: manifests, chunks--> Steam CDN   files -> gh_games\app_<id>\
 runtime     launcher --HTTPS ranged GET--> Valve CDN        hash-checked before use
 in game     game -> steam_api64 (ours) -> [Valve runtime, engine build only] -> Steam
```

## Files in this folder

| File | Covers |
| --- | --- |
| [sign-in.md](sign-in.md) | CM connection, QR sign-in, the saved token, skipping sign-in |
| [library-and-downloads.md](library-and-downloads.md) | Owned library, art, play time, depot download, verify, Workshop |
| [in-game.md](in-game.md) | What a running game sees; engine path; app context; friends and invites; 32-bit bridge |
| [runtime-fetch.md](runtime-fetch.md) | Fetching Valve's runtime on the console and why |

Related: [../launcher/library.md](../launcher/library.md), [../launcher/overlay.md](../launcher/overlay.md),
[../packages.md](../packages.md), [../reference/knobs.md](../reference/knobs.md),
[../reference/known-limits.md](../reference/known-limits.md).
