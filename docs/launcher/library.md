# The library

What this covers: where the rows on the library wall come from, how a row finds its executable and its title config, and how art, play time and compatibility marks are attached.
Where the code is: `src/loader/launcher_ui.h` (`LibrarySource`, `kLuiSources`, `LuiEnumerate`), `src/loader/gh_art.h`, `src/loader/gh_custom.h`.

## Quick Play and Home pins

The experimental Steam build keeps a row of up to five recent games on Home. Press **X**, or move down past the bottom tiles, then highlight a game and press **A** to play. A new console shows recent installed titles reported by Steam. The console also remembers local launches after Steam setup, including games added locally. A launch in this list can still fail. Incomplete, blocked and transferring games are excluded. The normal Steam, Workshop and game startup checks still apply.

Press **Y** on Home to see pinned shortcuts. Press **Y** again to edit up to 25 pins. A game pin opens the full game page. Pin an individual game or its Workshop loadouts from **Game options**, or press **X** on a recent game. Pins also support direct shortcuts to tools, settings and updates. Shortcuts are local to this installation. Unavailable pins stay hidden on Home and can be removed in the editor. A shortcut never grants access to a game.

## Garry’s Mod title screen

**Play** opens the game's own menu on the Steam public x64 branch. It preserves the selected Workshop loadout. If you see **Verify public**, finish the one-time check with Steam signed in. It requests current public manifests and reuses matching files.

In the recommended controller layout, a D-pad key stays down while you hold its direction, including when the game shows a cursor. You can still use the left stick and **A** for menu navigation. Press the right stick to switch between selection and pointer controls while a menu is visible. Explicit Focus and Pointer modes still reserve the D-pad for navigation.

An installation already verified on 0.1.2.111 can use **Play** directly. Updates preserve an existing nonempty `garrysmod/cfg/config.cfg` up to 256 KiB. A previous reset may require rebinding once. Quit normally so the game has a chance to save the changes.

To check multiplayer, sign in to Steam and open the game’s **Internet** list. Nexia checks the same Steam request for replies the game missed. Filters still apply, and a listing does not guarantee a server will accept a join.

## Geometry Dash

Use the **left stick** to move the cursor over the button you want. Press and release **A** to click or keep it held to drag. **X** sends Space for jumping and **B** sends Escape. The pointer can redraw between frames even if the game takes longer to respond. If you previously saved a different layout, select the game's recommended profile. The recommended layout keeps the same controller from sending an extra set of XInput events. Choose **Off** to let the game read that controller directly. Only press **A** on a notice if you want to accept it.

Open **System → Console tools → Graphics profiles → Geometry Dash** to change the internal resolution for the next launch. The TV output stays full size. Automatic uses the native guest display resolution. Game settings preserves the original window size. Performance uses 384 × 216, Compact uses the previous 480 × 270 default, Balanced uses 640 × 360 and Quality uses 960 × 540. A lower internal resolution can improve frame rate at the cost of sharpness. Nexia does not change this choice during play.

## Game recovery

- **Garry’s Mod** uses the public Windows x64 build. With Steam signed in, select **Verify public** on an older installation. Nexia checks the existing files against Steam, repairs mismatches and checks the engine, launcher, client, server and base content. Press **Play** when verification finishes.
- **Half-Life** lets the game generate fresh navigation data for the final tram station when the map has navigation nodes. Load a save from before the final station to test this. A save made when the door is stuck may already contain a stalled sequence.
- **Half-Life** also offers a one-time campaign start. Open the installed game in Library, move right to **Game options**, press **A**, then select **Start after tram (new game)**. The game starts Anomalous Materials fresh and may update its autosaves. The next **Play** starts normally. Use **Load Game** for an earlier manual save.

## Console tools

Go to **System → Console tools**. With the controller, use **A** to select, **B** to go back and the D-pad or left stick to move.

| Tool | What to check |
| --- | --- |
| Travel check | Pick a game to review the executable, saved artwork and description, and required Steam runtime. Launch it once offline before your trip. Local files alone cannot confirm that a game supports offline play. |
| Storage manager | Check games, Workshop, saves, restore points, incomplete installs and caches. **RB** opens the installed list and **A** opens a game's page. **LB** returns to totals. Counts cover managed folders only. |
| Save backups | Review restore points or create one before changing a campaign. Restoration asks for confirmation and makes a safety copy before replacing matching slots. |
| Launch history | Open one of the last 24 entries for its outcome, last recorded stage, available error codes and recovery advice. An interrupted session identifies where recording stopped. It cannot establish the cause of a crash. |
| Graphics profiles | Choose a rendering resolution for a supported game. |
| Stick calibration | Check both sticks at rest and review the recommended deadzones before saving to a game and player. |

See [Local campaign saves and launch history](#local-campaign-saves-and-launch-history) for supported games, storage limits and restore behavior. Custom installs, Workshop files, settings and remote Steam Cloud files are outside the backup.

## Rows and sources

Every wall item is a `LauncherItem`: display name, guest path (the exe), app id, a `kind` (`kLaunch`, `kPlaceholder`, `kAcquire`), the source that produced it, flags (`incomplete`, `blocked`), and a play record.

Rows are produced by a table of `LibrarySource` entries. Each has an `id`, an `enumerate` function, and optionally `enrich` (add data to rows), `nameFor`, `acquire` (download or repair, with modes new / resume / verify), `canVerify`, and the `service` it provides.

Built-in sources (`kLuiSources`):

| Id | What it lists | Where it looks |
|---|---|---|
| `installed` | Game folders on the console | `D:\DevelopmentFiles\gh_games\`, then `LocalState\game\` |
| `configured` | One explicit guest | `LocalState\ghguest.txt` (a path to an exe) |
| `usb` | Folders the user points at | `LocalState\ghlibrary.txt`, one absolute path per line |
| `custom` | Games added from a PC | `D:\DevelopmentFiles\gh_custom\<id>\` |

The `usb` source needs the list file because the app container cannot enumerate the root of a removable drive; it can only open paths it is given.

The library shows playable files and resumable managed installs. A saved USB path reappears when its file becomes accessible. Steam games remain visible when their cover is unavailable.

Add-ons can supply more sources through the add-on ABI (`gh_addon_abi.h`, up to four add-ons). The Steam add-on supplies the owned library and the ability to download; see [../steam/README.md](../steam/README.md). An add-on is an installed package whose `addon.dll` is verified against the hash in its manifest before it is loaded.

### What `LuiEnumerate` does

1. Runs every source's `enumerate`.
2. For add-on rows, `LuiAddonEnum` removes owned rows that are already installed (matching by app id, name, folder or exe base name), moves the play record onto the installed row, and gives that row the add-on's `acquire` so it can be resumed or verified.
3. Uses title configs to enrich matching games. Installing a compatibility profile alone adds no game to the library. A supported title appears once it is installed locally or the signed-in Steam provider lists its app ID.
4. Runs every source's `enrich`.
5. Blocks rows whose title config needs a service nobody provides. The row stays visible and says what it needs (for example, that it needs the Steam add-on).
6. Passes the eligible Steam app IDs to the background workers that save each game page for offline use.

## The `installed` source

For each folder, `LuiSrcInstalled`:

- Finds the app id with `LuiReadAppIdFile`: `steam_appid.txt`, else the `app=` line in `gh_install.txt`, else a folder name of the form `app_<id>`.
- Finds the exe. If a title config matches the app id and has a `launch` path, that is used. Otherwise `LuiPickExe` guesses: an Unreal `*-Shipping.exe` under `<Project>\Binaries\Win64`, else `<folder>.exe`, else the largest exe that is not a helper (`LuiIsHelperExe` filters crash reporters, redistributable installers and the like).
- Marks the row `incomplete` if `gh_install.txt` says `complete=0` or the exe is smaller than 64 bytes (a placeholder). Incomplete rows show "Part copied" and offer Resume.

To add a game by hand, copy its folder under one of the two roots. See [../deploying.md](../deploying.md) for how to get files onto a console.

## Custom games (`gh_custom.h`)

A custom game is a folder the user uploaded from a browser ([web-manage.md](web-manage.md)). Each lives in `gh_custom\<id>\` where `<id>` is 12 lowercase hex characters, with:

- `gh_custom.json`: `name`, `exe` (relative path), `args`, `arch`, `added`, `bytes`, and the last run's outcome.
- `gh_custom_lastrun.txt`: the scrubbed tail of the last run's log.
- Uploads in progress sit in `gh_custom\.staging\<id>\` and can be resumed.

Custom rows are deliberately second-class:

- They are never matched to a title config, so no per-title fixes apply.
- They get no art and no compatibility mark. The title screen says the file is the user's own and untested.
- They run without the Steam runtime, even if the folder looks like a Steam game (`LooksSteamy` only produces a warning).
- A 32-bit exe is blocked unless the build includes the x86 guest track.

`InspectExe` reads the PE header to report architecture and whether the file is runnable; `ListExes` and `DefaultExe` drive the exe picker in the browser page.

## Names

`LuiRowName` picks, in order: the source's `nameFor`, the title config's name, the exe's base name.

## Title config resolution

`LuiTitleFor` calls `GhTitleMatch(exe, appId)`. A title config (a small package of per-title settings) matches by Steam app id or by exe name. It can supply the display name, the `launch` path, required services, a default input profile, and loader settings. An installed title package overrides the copy that shipped in the app. Custom rows skip this entirely. Details: [../packages.md](../packages.md).

## Art (`gh_art.h`)

The console requests public Steam media by app ID for titles in the current account’s saved library and for installed Steam games in the managed game directories. Installed entries need an executable and a file-backed app ID. A folder name, a title configuration, a custom executable or an existing artwork file cannot authorize a request. Opening a game and starting Steam are independent of this cache.

- Library tiles use portrait capsules. Home keeps a portrait cover beside the wide banner on Last played, Quick Play and game pins. This preserves the key art on games such as Portal whose banner is mostly background. A late banner never replaces a zoomed cover. Game pages use wide banners, with Steam’s own wide header as a fallback.
- Disk reads and WIC decoding run independently of network requests. A Steam timeout leaves previously saved pictures available. New pictures replace files atomically after decoding.
- Visible entries get priority. While Nexia is running, it works through covers and banners for the entire eligible library in the background, starting with recently played local installations. You can leave a game unopened and still read its saved page later.
- Art goes to `D:\DevelopmentFiles\gh_art\` when available, with package LocalState as the fallback. Nexia reads existing pictures from both locations after an update and keeps saved files when space runs low. New saves leave 256 MiB free on the development volume and 64 MiB in LocalState on a separate volume. When both folders share a volume or the system cannot distinguish them, Nexia keeps the larger reserve. If one location cannot accept a file, Nexia tries the other and retains previously saved pages. The display keeps up to 44 covers and six banners in the bitmap cache. The six slots fit Last played and five different game pins.
- A confirmed missing asset can be remembered for 14 days. Network errors, rate limits and malformed replies remain retryable. Uncached assets need an internet connection to download.

Game pages save their descriptions, review summaries, developer and publisher names, and trailer links on the development volume or in package LocalState. The launcher reads existing per-game records from either location. A page can show its saved details while refreshing a listing older than seven days. Background page downloads yield to game installs.

A title with no art gets a typographic plate drawn from its name. It never gets another title's picture or a generic placeholder image.

Layouts ask for art through a provider seam in `gh_ui.h` (`GhUiSetArtProvider`, `GhUiArtDraw`), so the UI code and the harness do not depend on the network.

## Play time

Play time comes from the source that owns the title. The Steam add-on reports total minutes, minutes in the last two weeks, and last-played time with the owned list; no extra request is made. `LuiPlayLine` formats it for the title screen ("Never played" when zero). Rows from other sources have no play record.

## Compatibility marks

Each wall row can carry a status dot from the compatibility dataset (`ghcompat::DotFor`), and the title screen a one-line summary (`ghcompat::LineFor`). Status is shown by shape as well as colour, so it survives any theme and colour-blindness:

| Status | Shape | Role |
|---|---|---|
| Good | Filled dot | `accent` |
| Partial | Ring | `textDim` |
| Bad | Block | `warn` |

Titles with no record show no mark. The dataset and how to contribute to it: [../compatibility.md](../compatibility.md).

## Uninstall and verify

X on a title screen uninstalls after a confirmation prompt. It only removes folders the launcher manages (`LuiCanUninstall`); a USB or configured path is never deleted. VIEW verifies files when the row's source supports it (`canVerify`), which re-downloads anything that does not match.

## Steam Store

Open **Home → Store**. Use the D-pad or left stick to move between the category rail and the games. **A** opens a category or game, and **B** goes back. Search Steam by title, or browse new releases, top sellers and deals. Opening a listing lets you check the description and any available Nexia compatibility information before buying.

The product page can open Steam’s official website in the Xbox browser. Sign in there with the same Steam account you use in Nexia. Valve handles the cart, regional availability, final price, payment and any Steam Guard approval. The browser has its own sign-in session. If the console has no usable browser, the product’s QR code opens the same public listing on another device.

After a purchase or free license claim, return from the Xbox browser to the product in Nexia. The launcher requests an ownership refresh when Xbox reports the return. If the game is missing or the console did not report a return, select **Check ownership**. When the signed-in Steam account reports the game, open its library page to install it. Unowned search results stay in the Store. Each game’s Xbox compatibility is tracked separately from whether the account owns it.

**Home → Search** combines installed games, other owned games and public Steam matches. Local matches remain available during a network outage. **Y** in the Library still filters that library. Store tiles use Xbox-specific compatibility records. **Untested here** means the dataset has no matching result for the current console.

**Wishlist** stores up to 128 games per signed-in Steam account on this console. It does not change your Steam account's own wishlist. Press **Y** on the category to refresh public offers. Price drops compare observed prices from the same country and currency. Steam confirms the final amount at checkout.

**For you** looks up public related games for up to two titles in the owned library and filters out known purchases. Only those game IDs are used as suggestions for the public lookup. Details, artwork and price requests to Steam require an internet connection on first use.

## Steam game details

On the experimental launcher, open a game from the library. The title artwork, playtime and Play, Install or Resume button head the page. Scroll down with the D-pad or left stick for the description, developer, publisher, player reviews and trailers available for an owned Steam title. The footer keeps the game's Verify, Uninstall and Mods or Workshop controls available. B returns to the library.

When preparing for travel, open Nexia online with your Steam library available. The launcher saves each eligible game's public English-language US Steam listing, cover and background automatically. Opening a particular page prioritizes it. Once saved, you can browse it offline using the same console and library. Large libraries need more time and storage for their first pass. The page shows when its details were last saved. Steam supplies descriptions, credits, review counts and trailer links where available. Playing a trailer requires a connection.

Select a trailer with the D-pad and press A to play it inside the page. Press A again for fullscreen. In fullscreen, D-pad left or right skips ten seconds on seekable video. A pauses, resumes or replays, and B returns to the same trailer on the game page with its playback position and pause state intact. B from the inline player closes playback. The timer uses the platform media session’s elapsed time and duration. A duration of `--:--` means the player has not received a length from the source. If Xbox cannot decode the stream, A offers the official Steam store page in the system browser. The launcher only requests the video after selecting Watch trailer. Playback and browser availability still require Series X verification.

Installing, resuming or verifying with the bundled Steam provider keeps the same game page open. A fixed tray shows the current phase, file count and live download, read and write rates. Scroll to read the listing or watch a trailer while the worker runs. A on the overview or B on the page returns to the library with the worker still running. X stops that title's transfer. An install that finishes while the overview is selected returns to the library. Reading or playing a trailer keeps the page open when the job finishes.

Read speed measures bytes read from existing game files during validation and resumption. A fresh install can show Idle because downloaded chunks are verified in memory and written to disk. The overview also shows cumulative bytes read and written so short checks are visible after they finish.

## Game graphics presets

**System → Console tools → Graphics profiles** stores a launch preference on this Xbox for each supported Steam title. Half-Life, Half-Life 2, Garry's Mod, Portal and the original Counter-Strike offer **Performance** (720p), **Balanced** (900p) and **Quality** (1080p). Nexia requests the game's own 16:9 rendering mode on the next launch. If the guest display is smaller, it requests the highest mode that fits. Select **Game settings** to restore the original launch options.

**Automatic** is available for Half-Life, Half-Life 2 and Garry's Mod on a recognized Series X. It requests the closest supported 16:9 size within the guest display, up to 1080p. The signed title record identifies the game, compatible engine and eligible console. Custom launches and explicit resolution arguments take precedence. Automated coverage checks profile selection, display bounds and override handling. FPS and presentation at each new preset still need Series X testing.

## Local campaign saves and launch history

**Save backups** keeps four restore points per supported game on this console. The launcher checks for changed campaign saves before a managed game starts and after a normal return once the guest has stopped. **Back up now** runs the same check on demand. The supported folders are Half-Life’s `valve/SAVE`, Half-Life 2’s `hl2/SAVE` and Portal’s `portal/SAVE`. Only direct `.sav` slots are included. A point holds up to 256 slots, 32 MiB per slot and 96 MiB in total. Unchanged saves reuse the most recent point.

To restore, select the game, choose a timestamp and confirm **Restore**. Nexia saves the current slots first. Matching slots are replaced and additional slots remain in place. If the launcher closes midway, it retries the restore before the same installation runs again. **Keep current slots** ends an unfinished restore and lets you choose a different point. Restore points stay in app-local storage across ordinary updates. Clearing app data or uninstalling Nexia can remove them.

**Launch history** shows up to 24 recent launches with the last recorded stage, final outcome when available and a recovery suggestion. A launcher interruption without a recorded exit appears as **Interrupted**. Steam setup or sign-in failures appear before guest execution. History and save points stay on this console independently of crash-sharing settings.
