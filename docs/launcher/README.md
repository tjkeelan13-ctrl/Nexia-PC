# The launcher

What this covers: the controller-driven front end you see before a game starts (library wall, title screen, packages, mods, themes, sign-in), the in-game overlay, and the two "manage" features.
Where the code is: `src/loader/launcher_ui.h` and the `gh_ui*.h`, `gh_theme.h`, `gh_art.h`, `gh_custom.h`, `gh_input.h`, `gh_web.h`, `gh_remote.h`, `gh_site.h` headers beside it.
How it was found: [launcher-and-library.md](../writeups/launcher-and-library.md) · [theming-and-compat-data.md](../writeups/theming-and-compat-data.md)

## What the launcher is

The launcher is not a separate program. It is the first phase of the same single process that later runs the game. `src/loader/guest_loader.cpp` includes `launcher_ui.h` once when it is compiled with `/DGH_LAUNCHER`; without that define the loader goes straight to the configured guest. See [../building.md](../building.md) for the build and [../architecture/overview.md](../architecture/overview.md) for the process model.

Consequences worth knowing before you read any of the code:

- Everything is header-only and lives in one translation unit. Headers rely on things defined earlier in `guest_loader.cpp` (`Diag`, `kLocalState`, `g_padState`, `g_gfx`, ...). Include order matters.
- It draws with Direct2D and DirectWrite into an offscreen texture (`g_lui.uiTex`) on the loader's D3D11-on-12 bridge; `LuiPresent` copies that to the back buffer. The canvas is always 1920x1080 with no DPI scaling.
- There is no retained UI tree. Each page is a blocking loop: read the pad, fill a view-model, draw, present, sleep.
- Once a guest owns the device, live text drawing no longer works. That one fact shapes the overlay (see [overlay.md](overlay.md)) and is why themes cannot be switched in-game.

## Source map

| File | Role |
|---|---|
| `launcher_ui.h` | All pages and their loops, the library sources, the overlay, the web/remote glue. Entry points: `LuiInit`, `LauncherPickGuest`. |
| `gh_ui.h` | Drawing primitives over the theme (`GhUiFill`, `GhUiTextDraw`, `GhUiHintBar`, `GhUiQr`, ...), brushes and text formats (`GhUiInit`, `GhUiApply`), the art provider seam. |
| `gh_ui_vm.h` | View-models: what a page hands to a layout (`GhUiListVM`, `GhUiModalVM`, `GhUiQrVM`, `GhUiProgressVM`, `GhUiMessageVM`, `GhUiChrome`). |
| `gh_ui_layout.h` | The `GhUiLayout` interface, the registry, and the page entry points (`GhUiPageList`, `GhUiPageGrid`, ...). |
| `gh_ui_layouts.h` | `GhUiLayoutsInit`: registers the compiled-in layouts. |
| `gh_ui_layout_list.h`, `_blades.h`, `_grid.h`, `_cabinet.h` | The four layouts. |
| `gh_ui_page_onboard.h` | First-run pages. |
| `gh_ui_page_themes.h`, `gh_ui_themegrid.h` | The Themes page and its wall of live miniatures. |
| `gh_theme.h` | Theme tokens, the `greenhouse.theme/1` parser, the theme store. |
| `gh_art.h` | Cover and banner art: fetch, cache, decode. |
| `gh_custom.h` | "Your own games": the on-disk store and the HTTP API the browser page talks to. |
| `gh_web.h` | The small LAN web server. |
| `gh_remote.h` | The console's half of the end-to-end encrypted phone protocol. Compiled into the Launcher only with `GH_REMOTE_RELAY`. |
| `gh_site.h` | The project website as the console sees it: one base URL (`GH_SITE_URL`, overridden by `LocalState\gh_site_url.txt`) and a JSON POST. Used for the default package repository and optional phone relay. |
| `gh_crypto.h` | Shared Windows CNG helpers (base64url, HMAC-SHA256, HKDF, AES-GCM, ECDH) used by `gh_remote.h`. |
| `gh_input.h` | Pad to keyboard/mouse profiles for the running game (edited from the overlay). |

Three headers that sound related but are not launcher code:

- `gh_ovl.h` is a file overlay for loose-file mods (see [../mods.md](../mods.md)). The in-game overlay UI is in `launcher_ui.h`.
- `gh_gdifont.h` serves a guest's GDI text calls from DirectWrite.
- `gh_cefwin.h` gives an in-process Chromium inside a guest the hidden windows and message queues it expects.

## Pages and navigation

In Nexia menus, **A** selects the highlighted item and **B** cancels or goes back one level. Use the **D-pad** or **left stick** to move focus. **LB** selects the previous tab or section and **RB** selects the next one on tabbed pages. Holding a direction scrolls after a short delay. Select and Back require a fresh press. A controller that reconnects with a button held waits for release. The game uses its normal bindings during play. To drive its menus, open **Menu + View → Game controls → Menu focus**. Choose **Game profile** in the same picker to restore gameplay controls.

| Page | Function | Reached by |
|---|---|---|
| First run | `LuiOnboardIfFirstRun` | Automatically, once |
| Sign-in (QR) | `LuiAddonSignInScreen` / `LuiDrawLogin` | When an add-on asks to sign in; B skips |
| Library wall | `LauncherPickGuest` / `LuiDrawMenu` | Start of every session |
| Title screen | `LuiDrawTitlePage` | A on a wall item |
| Settings | `LauncherSettings` | System → Settings, or Menu → Settings on the legacy wall |
| From a PC (Manage from a browser) | `LauncherFromPc` | System → Manage, or Menu → Manage on the legacy wall. Labelled "PC & phone" in a `GH_REMOTE_RELAY` build |
| Manage from anywhere | `LauncherRemote` | Y on PC & phone. Only in a build with `GH_REMOTE_RELAY` |
| Updates | `LauncherPackages` | START (Menu) on the wall |
| Mods / Workshop | `LauncherMods` / `LauncherWorkshop` | Game options on the title screen |
| Crash screen | `LauncherShowCrash` | After a guest ends badly |
| In-game overlay | `OverlayTick` / `OverlayBlit` | Menu + View together, while a game runs |

Wall controls: d-pad or left stick moves, A opens, Y searches, B backs out (search, title screen, drawers, query, in that order). X on a managed library tile opens an uninstall confirmation. On a title screen, select Play or Install, or move right to Game options for supported Workshop, Mods, Verify and Uninstall actions. LB and RB move between library filters or game-page sections.

The wall also runs maintenance jobs dropped as a text file, `LocalState\gh_cmd.txt` (ops: `list`, `install <appid>`, `resume`, `verify`, `uninstall <appid> --confirm <appid>`, `theme [id]`, `help`). The result is written to `gh_cmd_out.txt`. This is how the launcher is scripted without a controller; see [../deploying.md](../deploying.md).

## Nexia PC home

Home contains the game library, installed games, search, owned games ready to install, and the last played title when available. System contains Manage, Updates, Settings and available Diagnostics. Move right past Home’s tiles to enter System, or left past System’s tiles to return to Home. The D-pad and left stick enter on the same row. RB opens System, and LB returns to Home, restoring the last selected tile. A opens the selected tile. A pointer can select a tile, choose a heading or click the neighboring hub’s preview on the corresponding edge. B returns from the tab headings to the tiles, then from System to Home. At the Home root it keeps the current selection.

My games opens the owned and local library. Search opens its search field. Installed and Ready to install open the corresponding library drawers. Last played opens the newest playable local game's title page and uses its cached artwork and owned Steam store description when available. A description that exceeds the tile ends in an ellipsis. Home shows Ready to install in the second feature tile until there is an eligible play record. Manage opens the existing console management page. Updates lists signed add-ons and available versions. Its tile shows “No updates” after a successful check that finds none. The install action is available for new packages and newer versions. Settings groups Appearance, Controls and Diagnostics. Switch tabs with LB/RB or left/right. Select Theme or Text size to open its dropdown. Controls opens game and player bindings. Diagnostics offers available reports and experiments. The Crash reports page supports local ZIP export and private report delivery. [Crash report controls](crash-report.md)

Set `LocalState/gh_nexia_dashboard.txt` to `0` and relaunch to start in the legacy library. Set it to `1` to enable the dashboard on other builds. The experimental package shows Nexia PC in the Xbox app list and uses the blue and lime N tile. It retains the Greenhouse package family for updates. [Knob reference](../reference/knobs.md#launcher-dashboard)

Short original focus, select, back and tab cues accompany dashboard navigation. Toggle **System → Settings → Controls → Dashboard sounds** to mute them.

The My games tile uses an original AI-generated studio-style illustration of Xbox Series X, Series S and a controller. Its caption and focus ring are drawn by the dashboard.

Render the empty home off-console with `GH_UI_PAGE=dashboard toolchain/gh_ui_host/build.sh nexia-console`. The `dashboard-recent` fixture exercises the Last Played fallback, and `dashboard-cover` checks the owned-art frame with a generated texture. The `dashboard-system` fixture renders System. The `dashboard-transition` fixture pauses the slide between hubs. Turning off system animations or setting `gh_ui_motion.txt` to `0` keeps hub changes and focus feedback stationary. Use `settings`, `settings-dropdown` and `settings-diagnostics` to preview the controller settings flow. Run `toolchain/test_gh_ui_dashboard.sh` for the host navigation and status checks.

## Files in this directory

| File | Topic |
|---|---|
| [ui-and-layouts.md](ui-and-layouts.md) | The page/layout seam, title screen, settings, first run, the off-console UI harness |
| [theming.md](theming.md) | The theme schema, shipped and downloadable themes, authoring |
| [library.md](library.md) | Library sources, art, play time, compatibility marks |
| [input.md](input.md) | Pad, keyboard and mouse; the synthetic pad file; pad-to-keyboard profiles |
| [overlay.md](overlay.md) | The in-game overlay, and on-screen QR codes |
| [web-manage.md](web-manage.md) | Manage from a browser (LAN) |
| [remote-manage.md](remote-manage.md) | Manage from anywhere (phone, through a relay). Compiled out by default |

Related: [../packages.md](../packages.md), [../mods.md](../mods.md), [../compatibility.md](../compatibility.md), [../steam/README.md](../steam/README.md), [../reference/knobs.md](../reference/knobs.md), [../reference/diagnostics.md](../reference/diagnostics.md), [../reference/known-limits.md](../reference/known-limits.md).
