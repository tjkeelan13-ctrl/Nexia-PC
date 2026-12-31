# Changelog

## Experimental integration builds

- **Geometry Dash graphics** now use the full guest display resolution on Automatic. Large, compatible 2D sprites can share work across CPU cores. Compact keeps the former 480 × 270 option. [Graphics and controls](docs/launcher/library.md#geometry-dash)
- **Geometry Dash input** sends a fresh cursor position with every click and preserves the original press point between frames. The recommended layout uses the left stick to move and **A** to click or drag. Select **Off** to try the game’s own controller support.
- **Garry’s Mod** checks the existing Steam Internet list for successful replies when server notifications are missing. The public branch, in-game filters and Workshop selections stay in place.
- **Half-Life** now honors 32-bit floating-point control requests. If the guard still stalls at the station, press **Menu + View → Y → X**, then **A** to start Anomalous Materials. This starts a fresh chapter and can replace autosaves. **B** cancels. [Tram help](KNOWN_ISSUES.md#hl-006--guard-or-door-stalls-at-tram-arrival)
- **Automatic diagnostics** can distinguish parallel rendering, mouse event delivery, server list progress and an explicit chapter restart. Menu interaction, live listings, the guard and frame rate at full resolution need Series X testing.

- **Geometry Dash** returns to direct image upload after the black screen on 0.1.2.111. Simple textured sprites, color blending and screen expansion take shorter paths. Left stick moves the cursor and **A** clicks. Frame rate and visibility still need a Series X retest.
- **Garry’s Mod** keeps D-pad actions held when a menu shows its cursor. Steam updates preserve an existing player configuration. Play continues to open the public x64 title screen. [Controller and update notes](docs/launcher/library.md#garrys-mod-title-screen)
- **Server browser** forwards more Steam directory calls, handles delayed replies on older clients and reads favorites. Check the Internet tab with Steam signed in. Live listings and joining remain unverified.
- **Half-Life** checks the last tram stop’s walking routes and can restore a more complete graph to the private cache. Frame pacing targets 60 FPS on the arrival map only. Load a save from before the final station to restart that sequence.
- **Automatic diagnostics** can distinguish dark game frames from a visible cursor, show how far the Steam directory got and report the arrival graph checks. [Report contents](docs/launcher/crash-report.md#automatic-gameplay-reports)

- **Garry’s Mod** goes straight to the game’s title screen. Use **Verify public** once to check existing files against Steam’s public Windows x64 branch. Nexia now handles the game's local menu callbacks when its browser starts without a renderer handler.
- **Half-Life** gets a separate navigation cache at the last tram stop and checks for missing NPC settings. Load a save from before the final station to test the guard.
- **Geometry Dash** now has a visible controller mouse. Use the left stick to move, **A** to click or hold, **X** to jump and **B** to go back. The new 480 × 270 internal default trades sharpness for less software rendering. [Controls and graphics](docs/launcher/library.md#geometry-dash)
- **Steam setup** can recover verified libraries into one more clean location when unrelated files block all previous caches.
- **Automatic diagnostics** now distinguish menu initialization, tram navigation and graphics scaling. Real guard movement, title screen interaction and performance still need a Series X retest. [Report contents](docs/launcher/crash-report.md#automatic-gameplay-reports)

- **Geometry Dash** can now select a pixel format while its startup window still holds a graphics context. The OpenGL provider also handles core function and WGL extension queries. The game still needs a Series X startup test.
- **Automatic diagnostics** record gameplay, startup delays, frame gaps, recovery and controller connection state. The private inbox keeps summaries for up to three days. Your existing sharing choice carries forward. [Settings and report contents](docs/launcher/crash-report.md#automatic-gameplay-reports)
- **Half-Life** now reports intro map and navigation file changes automatically while sharing is on, even if the game keeps rendering. The guard at the tram door is still under investigation.

- **Garry’s Mod → Play** opens a controller menu in Nexia. Start Sandbox on Construct or Flatgrass, open the server browser or options, or try the original main menu. The choices without add-ons apply to one launch and keep your subscriptions.
- **Garry’s Mod menu** now checks the scripts and browser files behind the missing buttons. Nexia connects the renderer callbacks for both Windows and Nexia library loading. A healthy 0.1.2.107 installation keeps its verification record.
- **Idle controller** fixes a wait that could leave the Garry’s Mod window stuck when input stopped. During play Nexia keeps the display active and releases held controls if controller readings stall. Menu rendering, direct map launch and idle recovery still need a Series X retest.

- **Garry’s Mod** repairs old launch settings and prioritizes the public build’s 64-bit engine. Select **Verify public** once for an existing install. Nexia checks the game content and Windows files, reuses matching files and leaves Workshop subscriptions alone.
- **Steam downloads** retry a manifest if the connection drops after only part of it arrives.
- **Half-Life** now uses the game directory consistently for navigation files. If the guard still stalls, open **Library → Half-Life → Game options → Start after tram (new game)** to begin Anomalous Materials. This starts a fresh chapter for one launch. Normal Play and Load Game remain available.
- Guard movement and Garry’s Mod gameplay still need a Series X retest.

- **Steam QR sign-in** opens after a reinstall, even when a saved account can be recovered. To request a fresh code without signing out, highlight **System → Updates → Steam**, press **Menu (☰)** and select the QR option. [Sign-in and recovery](docs/steam/sign-in.md#qr-sign-in)
- **Steam connection recovery** tries a secure WebSocket on port 443 and an encrypted TCP connection. The sign-in screen now identifies which step failed. Live Steam sign-in still needs a Series X test.

- **One MSIX for Xbox** includes the Visual C++ runtime needed by the OpenGL renderer. Leave Xbox Device Portal’s dependency list empty. Existing VCLibs installations can stay in place.
- **Build verification** checks the graphics libraries for external runtime imports and tests rendering without a separately downloaded framework. Steam and game files still come from Valve on the console.

- **Half-Life Keyboard** now falls back to standard key labels when the console returns blank names. A repeat assertion can identify the calling component group in a shared report without collecting key names, paths, addresses or assertion text.
- **Geometry Dash** now tries the software OpenGL renderer from the Nexia PC console test. The new bridge handles pixel formats, contexts and frame delivery. Shared reports can show the last graphics step reached. Both crashes remain open pending Series X tests.
- If **Xbox Device Portal** requests the Visual C++ framework, add [Microsoft.VCLibs.x64.14.00.appx](https://github.com/tjkeelan13-ctrl/Nexia-PC/releases/download/nexia-gl-test-v1.0.16.1/Microsoft.VCLibs.x64.14.00.appx) as a dependency. The earlier OpenGL test used the same framework.

- **Home artwork** keeps Last played and all five Quick Play or pinned banners in memory together. Fixed cover and banner areas prevent repeated zoom changes, and keep the cover visible for games like Portal even when the wide image is mostly background.

- **Half-Life Keyboard investigation** corrects how the 32-bit runtime measures and truncates control labels. If a game still exits with a runtime abort, reports can distinguish seven failure categories without sending text or bindings. Opening Keyboard still needs an Xbox retest.

- **Home** adds a five-game Quick Play row, pins for games, Workshop loadouts and console tools, and a shortcut back to the selected title. Library backgrounds fade with the selection. Press **X** for Quick Play or **Y** for pins. [Home controls](docs/launcher/library.md#quick-play-and-home-pins)
- **Search** combines installed, owned and Steam Store titles. Store tiles show console-specific compatibility. Save a local wishlist, check regional price drops and browse recommendations. Returning from Steam checkout on Xbox requests a fresh ownership check. [Steam Store](docs/launcher/library.md#steam-store)
- **System → Console tools** adds Travel check, a storage breakdown, local launch history and campaign save backups for managed Half-Life, Half-Life 2 and Portal installs. [Recovery and storage](docs/launcher/library.md#console-tools)
- Choose graphics profiles for supported games, with optional Series X automatic resolution selection for Half-Life, Half-Life 2 and Garry’s Mod. Measure stick drift before saving personal deadzones. [Graphics](docs/launcher/library.md#game-graphics-presets) · [Calibration](docs/launcher/input.md#calibrate-stick-drift)
- **Menu + View → Quick settings** opens look speed, game mixer, Downloads and an optional FPS, frame-time and app memory display. Background installs ease off during uneven frames. Connection and transfer notifications appear on supported screens. [Quick settings](docs/launcher/overlay.md#quick-settings-and-performance)
- **Workshop loadouts** stores up to 12 sets per game, including an option to play without add-ons. Switching sets leaves Steam subscriptions intact. [Workshop](docs/steam/in-game.md)
- This experimental package still needs Series X hardware testing. The Half-Life tram and Keyboard settings issues and Geometry Dash startup remain open.

- Open **Store** on Home to search Steam and browse new releases, top sellers and deals with the controller. Open a game’s official Steam page to buy it or claim a free license. After returning, **Check ownership** connects the purchased game to its ordinary library page. [Using the Steam Store](docs/launcher/library.md#steam-store)

- Half-Life 2, Portal, Garry’s Mod, original Counter-Strike and the WASD + mouse preset share Half-Life’s right-stick aiming curve. For other games that accept controller and mouse input together, **Native + Half-Life look** gives the right stick the same response while keeping the game’s analog movement and buttons. [Controller presets](docs/launcher/input.md)

- When Steam rejects the current saved sign-in, Nexia signs out that session on the Xbox and requests a new QR approval. A network interruption or game account-confirmation timeout keeps the saved login available while the launcher rechecks. [Steam sign-in](docs/steam/sign-in.md#later-launches)
- In Half-Life, hold **Menu + View**, press **Y** and select **Send sequence report** to report a stalled guard or door while still in the game. The private report records fixed map, navigation-graph and frame observations and displays a delivery receipt. [Private sequence reports](docs/launcher/crash-report.md)
- Fixed 32-bit directory lookups that could disagree with file opens in the game's mapped folders, including navigation graph directories. The Half-Life tram arrival remains open for a Series X retest. [Guard and door investigation](KNOWN_ISSUES.md#hl-006--guard-or-door-stalls-at-tram-arrival)

- Nexia saves public descriptions, reviews, covers and backgrounds for every eligible Steam game page on the Xbox, including games you have never opened. Saved pages show when the details were updated. Trailer videos still stream. [Offline game pages](docs/launcher/library.md#steam-game-details)
- Use **Download this next** on a waiting game to move it ahead of the other queued installs. Both active transfers can continue. [Background downloads](docs/launcher/overlay.md#install-a-game-while-playing)
- When a game install runs out of measured space, its page shows how much to free for Resume. The estimate accounts for partial files, the installer’s reserve and other installs on that drive. [Disk space](docs/steam/library-and-downloads.md#disk-space)
- Press D-pad left or right during a fullscreen trailer to skip ten seconds when the stream supports seeking. [Trailer controls](docs/launcher/library.md#steam-game-details)

- After a game times out waiting for Steam account confirmation, **Sign in again on Xbox** lets you approve a new QR sign-in from Steam Mobile. Back returns to the library, and cancelling the QR keeps the existing account.
- Nexia saves public store descriptions, ratings and available trailer links per game on the Xbox. Previously downloaded covers and backgrounds can display for installed Steam games even when game sign-in is unavailable. Trailer playback uses the network.

- The Xbox Steam client can try another connection server during sign-in and downloads. An interrupted owned-library refresh retries automatically with the saved account. [Install an owned game with the Xbox alone](docs/steam/README.md#install-an-owned-game-with-the-xbox-alone)
- Games using the x64 Steam networking interface can now pass direct-IP listen and connect requests to their signed-in client. Garry’s Mod discovery, joining and Xbox hosting still need two-device tests. [In-game Steam support](docs/steam/in-game.md)

- Inside a game, open **Menu + View → Game controls** to select **Menu focus**, **Pointer**, or **Game profile**. In menu focus, A selects, B backs out, the D-pad or left stick moves the highlight, and LB/RB switch tabs in games with compatible keyboard controls. The recommended Half-Life, Garry’s Mod, Half-Life 2 and Portal layouts support automatic menu focus. You can save the bumper tab keys per game and player. [Using a controller in a game’s own menus](docs/launcher/input.md#using-a-controller-in-a-games-own-menus)

- Nexia menus share one controller layout. A selects, B goes back, and the D-pad and left stick move the highlight. LB/RB switch tabs in Settings, library filters and the in-game controller guide, and jump between sections on game pages.
- Game options, Workshop, Updates, crash recovery and the memory test now support selecting the displayed action with A. Reconnecting a controller or returning from a child menu suppresses inputs held during the transition.

- Half-Life’s 32-bit C runtime now formats mixed narrow and UTF-16 UI labels and handles long labels. In the game menu, the precision pointer wraps at either horizontal edge. The in-game guide exposes **Look / pointer speed** without opening Half-Life’s Keyboard tab.
- Geometry Dash now receives its window creation data before its first focus event, and can retrieve the pointer stored by its window class. Garry’s Mod’s public executable now finds libraries in its engine directory and beside the importing module.
- An authorized x64 failure report can identify the most recently called unresolved Windows SDK import on the traced guest entry thread. The report stores a numeric catalog ID. [Hardware observations and verification](COMPATIBILITY.md#december-4-series-x-retest-on-01236)

- Garry’s Mod now installs from Steam’s public branch and launches its public x64 executable. Existing managed beta installations offer **Install public**. Verification reuses matching files and preserves saves, Workshop data and files outside the public manifest. The original Counter-Strike (Steam app 10) has a local launch profile separate from Half-Life. [Steam installation](docs/steam/README.md)
- A 32-bit game’s process termination request now targets its own guest session. Nexia waits for guest threads to finish and requests a fresh launcher if shutdown stalls after an exit request. The x64 window now retains properties set by a game, and a caught Geometry Dash engine read fault uses fresh-process recovery. Half-Life Quit and Geometry Dash startup still need Xbox retests. [Hardware findings](COMPATIBILITY.md#geometry-dash-launch-report)
- In the Half-Life and Garry’s Mod controller presets, use the D-pad or left stick to move menu selection, A to confirm, B to go back and the bumpers to move between focusable controls. Click the right stick to use the pointer on a mouse-only page. Movement and look now receive independent filtered events and active aiming is sampled more often. [Controller bindings](docs/launcher/input.md)
- Removed the upstream crash-log submission from the launcher and paired browser. The Nexia failure screen still offers private reporting with a receipt and local diagnostics export. Quick and full memory tests retain separate results and receipts, including when automatic sharing is off. [Crash reports](docs/launcher/crash-report.md) · [Memory results](docs/architecture/nexia-spill.md#series-x-experiment-receipts-for-01228)
- The x86 loader now implements ANSI and Unicode key names and scan-code queries for binding screens, including alternate layouts. Half-Life’s Keyboard settings crash is still open. [Reported outcomes](COMPATIBILITY.md#half-life-session-end-report)

- Home previews System on the right, and System previews Home on the left. The D-pad, left stick, bumper hint and clickable preview agree with the direction of travel. Pressing outward at the end of the dashboard keeps the current selection.
- Quick and full memory tests can send their measurements to the private Nexia inbox and display a receipt. Auto reports also picks up an eligible test saved by a previous build. With automatic sharing off, press **Y** in **Settings → Diagnostics → Memory experiment** to send the saved result. [Memory experiment](docs/architecture/nexia-spill.md)
- Saved Steam sign-in now distinguishes local account loading, reconnecting and waiting for account confirmation. A timed-out request offers a retry or **B** to go back. A late successful sign-in can continue the game without a second login. Long saved sign-in records and Windows line endings are supported.
- Geometry Dash now preserves a caught game-engine read fault before cleanup. A full report can show whether window registration and window creation succeeded before the crash. The Series X startup blocker remains open. [Geometry Dash evidence](COMPATIBILITY.md#geometry-dash-launch-report)

- Steam runtime repair can recover when both development-volume cache folders fail their contents checks. Nexia copies only hash-verified libraries to a private fallback and leaves unknown files in place. This addresses the setup failure captured in two 0.1.2.24 Half-Life reports. [Changes to trailers, downloads, controls and the library in 0.1.2.25](https://github.com/tjkeelan13-ctrl/Nexia-PC/releases/tag/v0.1.2.25)

- Press **A** on a playing game-page trailer for fullscreen, **A** again to pause or resume, and **B** to return to the same place on the page. The video shows elapsed time and total duration when the player has it.
- The bundled Steam downloader reports verified bytes across all selected depots. Game-page progress shows two decimal places, and the download bars and file counter animate between confirmed samples. Failed, cancelled and completed transfers show their actual state immediately.
- The controller bindings picker now shows game covers beside their names. The selected game's artwork and a short, ellipsized description stay visible while editing either player's controls.
- Home opens with the saved Steam library while the owned list refreshes in the background. Play reuses valid runtime files across launches, including a previous repair cache. For a manual check, select Steam under **System → Updates** and press **RB** to repair the runtime.
- Half-Life and Garry's Mod have a lower default right-stick look deadzone. Half-Life's default RT jump follows the game's saved jump binding. Garry's Mod keeps A for click/fire and RT for jump, with LB scrolling up and RB scrolling down. Explicit player profiles retain their saved settings.
- A clean in-game Quit returns to the dashboard tile or library selection used to launch the game. Errors still open the report screen.
- The x64 Steam bridge now forwards server-directory requests, filters, results and cancellation to the signed-in Steam runtime. Garry's Mod gameplay and controller rebinding with zero add-ons are user-reported on Series X. Public server discovery and joining still need a hardware retest.

- Home and System now form a two-tab dashboard. Move the left stick or D-pad past a tile at either horizontal edge to change tabs. The next board peeks in at the screen edge. Manage, Updates, appearance and diagnostics live under System.
- The Nexia Console theme uses a shared Steam-inspired navy and blue palette, typography and focus treatment. Tiles enlarge on hover or controller focus, the boards slide between tabs and child menus open with a short reveal. Reduced motion skips the transitions. My games displays original photo-style artwork of a Series X, Series S and controller.
- Original synthesized sounds distinguish focus, selection, Back and tab changes. Switch them off under System → Settings → Controls → Dashboard sounds. If the audio output is missing at startup, a later navigation action can retry after the output becomes available.
- Closing a game page restores the selected title, library drawer, search query and grid position. Removing a game selects a nearby tile. Held buttons and old pointer positions no longer immediately move focus on return.
- Automatic private reports now include launch checkpoints. Manual **Arm next launch** is disabled while automatic reporting is enabled. A sent Nexia report shows a matching inbox receipt. A separately confirmed upstream submission identifies its own destination.
- Runtime setup repairs read-only partial files and damaged cached libraries when possible. A failed installation shows the stage that failed and can be retried without an unnecessary Steam process restart. [Steam startup and recovery](docs/steam/sign-in.md)
- The launcher skips unreadable stack and register data when describing a crash. A Geometry Dash report from 0.1.2.21 pointed to the exception observer. The game's startup failure still needs a Series X retest. [Hardware findings](COMPATIBILITY.md#geometry-dash-launch-report)


- The bundled Steam provider now builds identically under different checkout paths. CI independently rebuilds and compares the DLL before signing each experimental MSIX. The game-page, controller and Workshop changes shipped in the [0.1.2.19 release](https://github.com/tjkeelan13-ctrl/Nexia-PC/releases/tag/v0.1.2.19).

- Install a Steam game from its own page and keep reading or watching trailers while it downloads and verifies. The page shows cumulative disk reads and small rates in B/s or kB/s. Fresh installs can show **Idle** for disk reads while chunks are verified in memory.
- Home shows the last-played game's description and trims overflow with an ellipsis. **Settings** groups Appearance, Controller and Diagnostics. **Updates** shows package status and prevents reinstalling a current version. Press **X** on an installed library game to open its uninstall confirmation.
- The controller editor supports per-game and per-player mappings, two-button combinations, mouse-wheel ticks, and adjustable pointer sensitivity and deadzone. Use the D-pad for supported game menus or the right stick for a hollow precision cursor. Dashboard tiles have a small additional click margin. Half-Life and Garry's Mod get a classic FPS preset. Existing Half-Life 2 controls keep their prior default.
- Browse Workshop details and artwork before launch. Enable or disable mounted add-ons locally, or manage Steam subscriptions individually, by selection, across displayed results, or across the game's subscriptions. Unsubscribing from every add-on for the current game requires confirmation.
- Steam can restart Nexia once and resume the selected game when the runtime requires a fresh process. Active installs finish first. The x86 loader now handles configuration file renames and replacements through its guest filesystem. Half-Life's controls-overwrite crash still needs a Series X retest.
- Fresh installs enable private crash summaries with a three-day expiry. Settings keeps an explicit off choice. Reports recognize Garry's Mod, and certain x64 read faults can identify a launcher function. Geometry Dash still has a reported startup crash. [Compatibility results](COMPATIBILITY.md)
- Settings offers 128 MiB and 6 GiB synthetic memory experiments with bounded resident pages, verified disk restores and local results. The guest pager also handles partial final pages and rejected restores. Whether larger games can run on Series X remains unverified.
- Signed Xbox test packages, the public certificate, checksums and changes since the previous version are now available on public GitHub Releases. The downloadable MSIX uses the Nexia-PC filename.


- The Nexia Console theme opens on a tiled Home, Games and System dashboard. Original console illustrations, action icons and owned game artwork share one controller focus grid.
- Diagnostics and the game failure screen can send a private crash report and display the inbox receipt. A report can contain up to 16 observed loader events. A separate **Capture next launch** option records the last stage seen if a game closes the entire launcher. [Crash reporting](docs/launcher/crash-report.md)

- Owned Steam games now have one scrolling page for the artwork, playtime, primary action, description, reviews and available trailers. The controller returns from trailer playback to the same position on the page.
- The experimental launcher can restore a valid Steam session after reinstall on the same console, Windows user and package identity when protected storage is available. Confirmed sign-out clears the recovery copy. [Steam account storage](docs/steam/sign-in.md)
- The MSIX includes Nexia's Steam game bridge. Play reuses verified runtime files from the development volume, or downloads the three pinned libraries directly from Valve. Game sign-in shows its current step and accepts **B** to return to the library. A timeout preserves the saved account.
- Rebuilt the 32-bit C runtime forwarders. On the previous signed payload 232 of 234 exports failed the loader's lookup. All 234 resolve with the correction. The x64 crash observer also handles unreadable instruction bytes safely, and the launcher records terminal game outcomes before teardown. [Console reports](COMPATIBILITY.md#half-life-session-end-report)

- The launcher reacquires a controller after disconnect or a failed Windows Gaming Input read. Installed has a clean empty state and shows dimmed, selectable tiles for queued and active games.
- Steam can install two games at once, retain up to 16 active or queued requests, and continue transferring during gameplay inside Nexia. The progress screen returns to the library after verified completion. File counts exclude directory records, overlapping depots keep their selected payload, and failed installs stay resumable.
- Owned Steam title pages offer scrollable descriptions, player review summaries and trailers where Steam supplies them. The dashboard and progress screens have larger text, patterned panels and layouts checked at 720p and 1080p.
- The native x86 runner resolves nested ordinal imports and drains outstanding audio callbacks before releasing guest memory. Private crash summaries can now distinguish missing-import families and the component involved in certain x64 read faults. The reported Half-Life and Geometry Dash failures remain open. [Hardware evidence](COMPATIBILITY.md#half-life-session-end-report)

- Steam sign-in, the owned library and the optional in-game runtime share one Steam package entry. Play checks the installed runtime and its pinned files when a Steam title is selected.
- Steam transfers can continue during gameplay. The dashboard and the in-game guide share one download worker, the active account and the partial install on disk.
- Nexia PC now has its own Xbox tile and app name. Focused launcher controls and mouse hover use short animations that respect reduced motion. The GitHub landing page credits the original Greenhouse project.
- The native 32-bit runner owns its wait handle and reports distinct execution stops. The 64-bit guest gets a chance to handle access violations during startup and execution. The 0.1.2.11 Half-Life and Geometry Dash console reports remain open pending a hardware retest. [Compatibility results](COMPATIBILITY.md)

- Nexia Console opens on a controller home screen with an eligible last-played game, owned library, packages, themes and diagnostics. The launcher respects a saved theme choice.
- The library now lists owned Steam titles, actual installs and resumable transfers. Compatibility profiles no longer create game tiles. The bundled Steam provider keeps its cached library separate for each signed-in account.
- Bounded Steam downloads read directly into the destination buffer when the server supplies a usable length. Four test chunks required 72 WinHTTP reads, down from 264 for the same payload, with identical verified files.
- Session results distinguish nonzero exits, launch failures, runtime failures, crashes and missing exit evidence. Players can enable private three-day crash summaries in Diagnostics. [Crash sharing](services/crash-intake/README.md)

- The Steam progress screen now shows live download, disk read and disk write speeds during install, resume and verification.

- Steam game installs now fetch up to four chunks concurrently, including batches of small files. The download screen reports network and disk-write rates separately. Fast downloads defaults on in the Steam library profile and respects a saved off setting.

- Included Greenhouse's Steam library add-on in the signed launcher. Fresh installs can open QR sign-in at startup. In-place updates keep the saved account, and an installed Steam provider takes precedence. Games that require the separate in-game runtime can get it through Packages.

## v0.1 · In progress

- Established the Nexia PC vision, shared roadmap, architecture audit, build instructions, and Series X verification record.
- Based the milestone on Greenhouse `ecc0acaf615bf69960cc2adf3fa815bd13f294e6` with its history, license, notices, package identity, and upstream link retained.
- Added pinned dependency setup, fresh launcher staging, host tests, package inventory and architecture checks, and a GitHub Actions workflow for signing and downloading Xbox test MSIX artifacts.
- Retained the existing runtime and add-on interfaces. Xbox Series X qualification remains open.
