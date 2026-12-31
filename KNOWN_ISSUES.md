# Nexia PC known issues

This document tracks Nexia PC issues and requirements discovered through tester
reports. Unless explicitly marked verified, entries are not independently
reproduced. The current build milestone remains **v0.1**.

## NXP-GMOD-001

**Priority:** P0 — gameplay blocking

**Source:** Hardware baseline test #002

**Platform:** Xbox Series X Developer Mode

**Build:** Original Greenhouse

**Status:** User-reported; not independently reproduced

Garry's Mod launches, renders its title screen, plays audio, and loads subscribed
Workshop addons, but controller input is unusable. The tester cannot progress
beyond the title screen, so gameplay and frame rate remain untested.

**December 3 follow-up.** The original P0 describes baseline test #002. On a later Nexia PC build, one Series X player entered gameplay with zero add-ons and rebound controls in the game's Keyboard tab using the controller. Track bumper directions and aiming sensitivity separately from the original title-screen blocker. Add-on-enabled gameplay and independent reproduction remain open. [Hardware follow-up](COMPATIBILITY.md#series-x-follow-up-with-workshop-add-ons-disabled)

### Garry’s Mod menu labels and idle controller

**Empty Internet list on 0.1.2.112.** Steam accepted an Internet request, but no positive count or returned row was observed. The game thread can now check the same request for successful rows and deliver missing notifications in small groups. An empty upstream list can still yield zero results. Check first appearance, duplicates, refresh, cancellation and a join as separate outcomes.

**Controller and multiplayer follow-up.** A D-pad bind could send key-up as soon as an action made the cursor visible. The automatic input mode now retains the bind until release. Test a held menu and a new binding after a public update. Older Steam client calls now forward directory requests, frame processing and favorite entries. Check the Internet list, refresh and a normal join separately. A list request alone says nothing about which servers are visible in the menu.

The Series X photos show the background and unexpanded branch and version labels with the main buttons missing. Play now goes directly to the public x64 title screen. Verify against Steam once after updating. The local menu bridge supplies missing browser callbacks for the supported Chromium version. It defers to a working native handler. Check that menu buttons and text populate and that a map can start. Frame delivery alone cannot establish that the menu works.

The idle freeze is a separate player report. The opted-in main window can wake after an input-free interval and controller polling can release a stale reading. On a Series X, leave the pad untouched on a moving map, resume movement, then separately power-cycle the controller. Confirm world animation continues, aim resumes and Menu + View still opens the guide.

### NXP-GMOD-LOAD-001 — Exit during public-build loading

Open. The December 4 report on 0.1.2.36 records a frame, one or more calls to an unresolved API, and guest exit status 1. It contains no exception, API name or add-on count. The current candidate prioritizes the native engine over legacy root and search-path DLLs, starts in the writable game directory and verifies the Windows and content depots. Older managed installs show **Verify public** once. Reaching a playable map on Xbox is the acceptance check. [Three-title retest](COMPATIBILITY.md#december-4-series-x-retest-on-01236)

### NXP-GMOD-NET-001 — Find Multiplayer Game

The same player reported limited server browsing. The actual server count, selected filters and join outcome are unknown. The x64 bridge previously returned empty answers for flat server-list requests and could select the lobby interface when a game asked for the server directory. Test discovery and joining separately on hardware using an owned game and a signed-in session.

The public Steam branch offers a Windows x64 entry as well as the default Windows entry. The previous Nexia configuration explicitly selected the `x86-64` beta. Record the branch used before comparing server counts with the same filters and account. A branch change alone cannot establish why the original list was empty.

### Investigation targets

The following are investigation targets, not confirmed causes:

- Source engine input handling.
- SDL controller and event handling.
- XInput discovery, polling, and player assignment.
- Raw Input registration and delivery.
- Guest window activation and focus.
- Virtual mouse movement, button, and menu event delivery.

A host fixture reproduced an input queue defect in the x64 main-window path. A
filtered read could miss a matching key or click queued behind an unmatched event.
The opt-in fix passed the host regression, and the existing CEF window test passed
under Wine. The connection to the reported Garry's Mod failure still needs a
Series X run. [Window and input implementation](docs/architecture/window-input.md#activation-burst)

### Required direction

Prioritize a reusable Nexia PC Universal Input Engine instead of a one-off
Garry's Mod mapping. It must provide integrated controller support and
native-feeling menu navigation while allowing title-specific profiles where engine
behavior differs.

### Initial acceptance criteria

- A controller can navigate and activate the Garry's Mod title-screen menus without
  requiring a physical mouse or keyboard.
- Focus remains on the correct guest window while navigating menus and entering
  gameplay.
- Gameplay receives expected movement, camera, action, and pause/menu input.
- Virtual mouse behavior is available as an explicit fallback rather than the only
  usable input path.
- Input diagnostics identify the selected application profile, player assignment,
  active delivery path, and focus target without logging personal data.
- The same engine can be configured for Half-Life and Half-Life 2 without copying a
  title-specific implementation.

### Evidence needed

- Loader version and active Garry's Mod title configuration.
- Input-related diagnostic lines from launch through the blocked title screen.
- Controller model and assigned player slot.
- A re-test covering menu navigation, entering gameplay, and sustained input.

## NXP-INPUT-001 — Steam Input compatibility and reusable mapping are incomplete

**Source:** Hardware baseline tests #001–#003

**Status:** Required capability; investigation pending

Half-Life 2 reportedly has working controller input and rebinding, while Garry's
Mod is blocked at its title screen by unusable input. Nexia PC does not yet have a
documented, reusable input architecture that explains and supports both paths.

### Investigation targets

- Compare the input initialization, device discovery, focus, and event-delivery
  paths used by Half-Life 2 and Garry's Mod.
- Investigate official Steam Input integration and `ISteamInput` compatibility.
- Determine whether Steam controller configurations and community layouts can be
  imported through supported interfaces.
- Define an independent Steam Input-style mapping path for applications that
  cannot use the official path.
- Provide an in-game controller configuration overlay.
- Preserve independent application-specific and player-specific bindings.

These are requirements and investigation targets, not claims that the current
build supports the features or that any named subsystem causes the Garry's Mod
failure.

## NXP-DL-001 — Slow Steam game downloads on Series X

A tester reported a sustained rate around “2 mbps” in Greenhouse and much higher throughput in desktop Steam. The game, exact display units, elapsed time and storage device were not recorded. Earlier Greenhouse builds displayed processed game data in MB/s. Inspection found sequential chunk requests and per-request connection setup. The code contains no explicit 2 Mbps bandwidth limit.

The experimental downloader overlaps requests. Its progress screen shows download, disk read and disk write speeds alongside transfer totals and elapsed time. Record these during a direct Series X game install to check whether the reported bottleneck persists. Xbox network throughput remains unmeasured. [Downloader and measurements](docs/steam/library-and-downloads.md#direct-downloads-in-nexia)

## NXP-PERF-001 — No reliable FPS or frame-time monitor

**Source:** Hardware baseline test #003

**Status:** Instrumentation required

Half-Life 2 was estimated to run near 120 FPS, but no FPS counter or frame-time
capture was available. The estimate is not verified and must not be recorded as a
measured performance result.

### Required behavior

- Report current, average, low-percentile, and target FPS from measured presents.
- Report frame-time data suitable for identifying uneven pacing and sustained
  misses.
- Separate guest rendering rate from host presentation rate when they differ.
- Make monitoring available during single-player and split-screen testing.
- Use measured data to select or fall back between adaptive 120 FPS and stable
  60 FPS targets.

## NXP-HL2-001 — Half-Life 2 campaign couch co-op is unavailable

**Source:** Hardware baseline test #003

**Status:** Required capability; implementation pending

Single-player campaign gameplay reportedly works, but couch co-op is unavailable.
Synergy is the first campaign co-op target to investigate; it is not yet confirmed
compatible with Nexia PC or the Xbox app-container constraints.

### Required behavior

- Two independent player input profiles and controller assignments.
- Vertical split-screen by default with selectable horizontal split-screen.
- Equal, aspect-correct viewports without uneven stretching.
- Stable 60 FPS fallback when 120 FPS is not sustainable.
- Independent game state and camera control for both players through the selected
  co-op implementation.
- Clear evidence separating Synergy compatibility, split-screen composition, and
  input routing results.

## HL-001 — Virtual-mouse-first controller behavior

**Source:** Hardware baseline test #001

**Platform:** Xbox Series X Developer Mode

**Title:** Half-Life

**Status:** User-reported; investigation required

A Series X player reports that the cursor improved, the Half-Life layout appeared inactive, and using the usual RT jump caused unexpected movement in one direction. The active saved layout and the cause of that movement were not captured. The new Half-Life preset follows the game's saved jump key and waits for a centred stick before sending movement. Verify RT at rest, then an intentional diagonal, with the active player and preset recorded.

Half-Life currently depends too heavily on a virtual mouse for gameplay and menu
navigation. This does not provide a console-native control experience.

### Required behavior

- Direct right-stick camera movement.
- Native analog movement where the game supports it.
- Controller-based menu navigation.
- Mouse cursor hidden during gameplay.
- Virtual mouse retained only as an optional fallback.
- Independent, customizable application and per-player input profiles.

### Investigation notes

- Determine which Half-Life input path is active on the reported build.
- Separate gameplay camera input from menu pointer input.
- Confirm that cursor visibility changes correctly between menus and gameplay.
- Verify that two player profiles can use separate mappings without shared state.

The player reported uneven camera motion when strafing and turning in some games, especially when the sticks point in opposite directions. Half-Life is the player’s reference for smooth aiming. This remains open for comparison in another title on Series X. [Controller retest](COMPATIBILITY.md#moving-and-looking-at-the-same-time)

## HL-002 — Crash on opening keyboard settings

**Visible menu on 0.1.2.112.** The controller cursor moved but the notice could not be dismissed. The mouse layout now keeps the point and button state with each click, refreshes the position at button-down and leaves the controller available to Nexia while hiding its XInput device from the game. A dispatched click is not proof of acceptance. The game still needs a real controller test. Automatic now uses the full guest resolution. The cost depends on how many sprites meet the parallel renderer’s requirements.

**Black screen on 0.1.2.111.** Successful presents can include an entirely dark frame. The controller cursor is drawn independently. The active display path now sends the expanded RGBA surface directly to the render target. Check the first menu, a click and sustained gameplay separately. A small sample of the source image can miss isolated bright pixels.

**0.1.2.109 reached the notice on Series X.** Startup succeeded in this test. The user reported severe lag and a missing usable cursor. The new controller profile and smaller software drawable need console testing. Check that the cursor lines up at all four edges, that a deliberate click works, and that level input remains responsive. Pointer-only redraws do not count toward game FPS.

**0.1.2.100 retest, still open.** A submitted report narrows the native x86 stop to an assertion after a frame, exit code 3. The report contains no assertion expression or menu identity. A synthetic test reproduced missing key names when the platform exposes the API but returns an empty result. The new fallback handles those calls. Its connection to the assertion is unverified. A repeat assertion in a recognized component can identify its group in the existing private report.

**December 12 follow-up.** The player still reports a crash entering Keyboard. A 0.1.2.99 Half-Life report recorded a frame followed by a native x86 CRT abort with exit code 3. It cannot identify the active menu. The released DLL failed a separate host test for narrow control labels. The correction passes the same test. Keep HL-002 open until the full [controller retest](COMPATIBILITY.md#december-12-dashboard-and-half-life-retest) succeeds on Series X.

**December 4 follow-up.** Hovering over the tab is sufficient according to the player. The inbox recorded a native x86 return of 3 after a frame. Host tests reproduced a C runtime bug formatting binding labels with the previous package. Opening, using and leaving the Keyboard tab on the console remain the acceptance checks. Controller sensitivity can also be adjusted from the in-game Nexia guide. [Retest record and controls](COMPATIBILITY.md#december-4-series-x-retest-on-01236)

**Source:** Hardware baseline test #001

**Platform:** Xbox Series X Developer Mode

**Title:** Half-Life

**Open** until the failing call and hardware behavior are established.

The original report described a crash opening keyboard settings with working movement, aiming and campaign save/load.

A later Series X report confirms that the game starts and runs well but still crashes when overwriting controls. Keep opening the menu and saving a changed binding as separate reproduction steps. Native x86 file replacement now follows the same virtual filesystem path as file creation. A second correction removes an invalid iterator range in rename logging. A Windows fixture replaced the same binding file repeatedly and preserved its existing data when a replacement failed. Neither fault has been linked to the reported game crash on hardware.

### Investigation requirements

- Reproduce from a fresh launch and compare opening keyboard settings with opening another settings page.
- Capture the loader version from the diagnostic header.
- Capture the relevant diagnostic tail after reproducing the crash.
- Re-test from a clean configuration to distinguish a persistent bad setting from
  a settings-menu or renderer failure.
- Verify that restarting after the crash restores a usable configuration.

The player again reported a crash **opening** the Keyboard settings page. Two 0.1.2.28 reports confirm failures after a presented frame on the x86 path. Neither identifies the page being opened. [Hardware evidence](COMPATIBILITY.md#half-life-session-end-report)

## HL-003 — Frame-rate validation

**Source:** Hardware baseline test #001

**Platform:** Xbox Series X Developer Mode

**Title:** Half-Life

**Status:** User-reported performance baseline

The reported frame rate is 60 FPS with working audio. Stable 60 FPS is the current
acceptance baseline. A 120 FPS mode should be investigated only after controller
behavior and settings stability are reliable, and it must fall back cleanly to
60 FPS when 120 FPS cannot be sustained.

### Validation requirements

- Measure sustained frame rate during gameplay, loading, and menu transitions.
- Check frame pacing and audio stability, not only the displayed FPS counter.
- Compare 60 FPS and 120 FPS configurations using the same scene and settings.
- Confirm that the higher target does not introduce crashes, input instability, or
  uneven pacing.

## HL-004 — Half-Life session ended

**Latest hardware result:** Half-Life loaded and gameplay felt smooth in the player’s latest Series X test. Earlier startup failures remain part of the version history. The controls-write crash is tracked under HL-002.


**Open · User-reported.** The launcher showed “Session Ended” for Half-Life in
Series X Developer Mode. The build, trigger, and exit evidence are unavailable.
This occurrence has its own investigation. [Compatibility report](COMPATIBILITY.md#half-life-session-end-report)

Source review found that the legacy result screen could label a nonzero guest
exit “Session Ended” and that a prior run’s stub log could affect the current
result. The current classifier uses typed evidence from the current run.
Native x86 exit publication now retains the winning thread’s exit code and
fault type together. On 0.1.2.11 the player saw “Game stopped during execution.”
The corresponding native x86 report reached guest execution and recorded a generic runtime failure.
It carried no exit or exception code and did not flag a missing API. Later code distinguishes native setup, wait, dispatch and unreported-thread failures and gives the runner its own wait handle. The 0.1.2.14 hardware report narrows the missing x86 import to the C runtime. The specific function and Xbox retest are pending.

Private 0.1.2.18 and 0.1.2.21 reports recorded native x86 exit code 3 after a frame. Neither captured the menu action or a separate host crash.

### HL-005 — Crash or freeze on in-game Quit

The player reported that in-game Quit could either crash Half-Life or leave it frozen until Nexia was reset. The 0.1.2.28 reports recorded a post-frame access violation and a separate exit code 3. The triggering actions and whether Nexia completed teardown are unknown. Verify a return to the original game selection from the in-game Quit button separately from a quit initiated from the Nexia guide.

### HL-006 — Guard or door stalls at tram arrival

**0.1.2.112 follow-up.** The final station’s graph opened and frame pacing was active. No transition followed. A 32-bit runtime fix now applies game requests for precision and rounding, but the cause of the guard stall remains unconfirmed.

On an unmodified managed installation at the final tram stop, open **Menu + View → Y**. When **Start next chapter after tram** is available, press **X**, release it and press **A** to restart at Anomalous Materials. **B** cancels. This is a new chapter start. Unsaved progress is lost and automatic saves can change. Manual saves remain available. Wait for any transfer to finish before using this action. Opening the help screen does not send a report.

**Arrival retest.** The game reached the final station on 0.1.2.111 and opened a private graph for writing. Subsequent frame delivery does not establish that the guard reached the door. For recognized graphs, the launcher checks land routes for human-sized NPCs and prefers fully connected installed data when it improves the private copy. It also limits frame bursts on the last tram map. Use a save before the transition to test the whole script. The change does not force a door, move the guard or rewrite a save.

**Open. Campaign progression blocked, player movement and camera still responsive.** A prior upstream run crossed two opening map transitions. Its notes end before confirming that the guard opens the door. Valve's published game code uses map-specific navigation graphs and coordinates scripted movement and animation before firing a sequence's targets. Those are investigation targets. The reports received so far do not identify the exact entity or trigger in the retail map. [Original x86 run](docs/writeups/x86-native.md) · [Valve navigation code](https://github.com/ValveSoftware/halflife/blob/b1b5cf5892918535619b2937bb927e46cb097ba1/dlls/nodes.cpp) · [Valve scripted sequence code](https://github.com/ValveSoftware/halflife/blob/b1b5cf5892918535619b2937bb927e46cb097ba1/dlls/scripted.cpp)

Source inspection found that several 32-bit directory calls could miss the game directory that Nexia uses for file opens. The fix routes graph-directory creation, file attributes and enumeration through the same guest filesystem. A synthetic mapped-directory test covers these calls. The next change also uses the writable install for new relative files, the native working directory and x86 full-path calls. Whether this accounts for the guard on Series X is still open.

To keep playing, open **Library → Half-Life → Game options → Start after tram (new game)**. This requests a fresh start on `c1a0` for one launch, leaving normal Play available. The game can update autosave slots. Test the guard separately using an earlier save.

The player still saw a stationary guard after 0.1.2.109 opened the arrival graph and kept presenting frames. For the stock arrival map with multiple navigation nodes, Nexia now lets GoldSrc build a separate graph keyed to the installed map. The shipped file and saves stay in place. The launcher checks for missing or empty NPC settings in managed Steam installs. A save from before the last map transition avoids restoring a stalled script.

The navigation change in 0.1.2.107 did not resolve the reported stall. With [automatic diagnostics](docs/launcher/crash-report.md#automatic-gameplay-reports) on, leave the game running at the stuck door for at least 15 seconds. Check the inbox for map and graph changes and subsequent samples. These observations do not establish the guard’s position or whether a trigger fired.

To add a manual report if the guard stops while movement still works, open **Menu + View** while still on the tram, press **Y**, then **A** to send the sequence report. The last recognized map read, matching graph-file lookup and recent game-frame activity give the next investigation a specific checkpoint. A missing graph can also be rebuilt during normal play.

The console acceptance check is to load a save from before arrival, let the tram reach the platform, and observe the guard opening the door and the player walking through into the next section. A successful map load, a working camera, or a later crash alone cannot establish that result. [Player observation](COMPATIBILITY.md#half-life-tram-arrival-on-xbox-series-x)

## Steam game sign-in and missing library details on Series X

On December 11 the player reported seeing **Steam did not confirm the saved account in time**. The player also reported that their games lacked descriptions and artwork. The build number and account state at the time are unknown. That message identifies a wait during the game runtime’s account confirmation. The library’s separate Steam connection and public store requests can be checked independently.

For a console retest, leave the desktop PC off. Download an owned game on Xbox, open its game page while online, then disconnect the Xbox and reopen Nexia. Record whether the cover and description return for that title and whether other downloaded game pages survive a restart. Reconnect before testing the in-game Steam session. Hosting or joining another player requires a separate two-device test.

## NXP-STEAM-SETUP-001 — Steam runtime asks to retry setup

**Open on hardware.** A Series X player reported a startup installation retry and failure. The installed version and failing step were not confirmed. The private 0.1.2.21 Geometry Dash and Half-Life reports both reached game execution. Neither captured the separate setup retry. The loader can now replace read-only partial files and distinguish a provisioning failure from an account change that requires a fresh process. Runtime download, storage and validation failures still need a console retest.

Two subsequent Half-Life reports from 0.1.2.24 captured `steam_setup_cache_contents` before game launch. The runtime's primary and repair directories failed the loader's contents check. The inbox intentionally omits their file names.

A player also reported that after reinstalling the runtime, Geometry Dash stayed on “Signing in with the saved Steam account.” There is no matching build-specific account failure in the inbox. Keep this pre-launch stall separate from the game's recorded x64 exception. The other two games have no new hardware result for this run.

## NXP-GD-001

**0.1.2.100 retest, still open.** The player submitted an x64 engine read fault after the window handle was returned and before a recorded frame. There was no missing API or declined OpenGL event. The experimental Geometry Dash profile now supplies a real software WGL context for the main window. A shared report can indicate acquisition of a device context, successful pixel format selection, context binding and a successful swap. Missing events alone cannot prove a cause. This path still needs a Series X test. A leaked live drawable disables reuse for the rest of the app process.

**December 4 follow-up.** The 0.1.2.36 engine read fault occurred after a window handle was returned. The next build enables the window creation messages and per-window pointer storage used by GLFW 3.1 for Geometry Dash. A source-built client now recovers its pointer on first focus. The package’s default OpenGL library still declines context creation. The previous report never recorded that call. Startup and the first rendered game frame remain open. [Retest record](COMPATIBILITY.md#december-4-series-x-retest-on-01236)

**Open · Launch blocker.** Geometry Dash closed at startup on Series X. An opt-in 0.1.2.11 report identified an x64 access violation during guest execution (`0xC0000005`). The launcher had not recorded a presented frame. No missing API indicator or exit code was present. The report alone cannot identify the faulting component.

A 0.1.2.105 report recorded a read fault in the game engine after the first current GL context and before any observed swap. The packaged GL test now covers a helper retaining its device context while the game selects its pixel format. It also checks the platform extension strings and core query functions. A new failure can identify a second device context acquisition, format selection and context binding before the first swap. These checks cannot establish the precise instruction or confirm startup on hardware.

The 0.1.2.21 signed package maps the latest reported launcher fault to `CrashObserverVehInner`. Investigate whether the observer can preserve the original exception when its own diagnostic reads fail. The original startup failure and the reason the whole app closed remain open. [Versioned findings](COMPATIBILITY.md#geometry-dash-launch-report)

The observer's checked diagnostic reads shipped in 0.1.2.24. Two reports from that build attributed the read access violation to a game-engine module after entry. The startup blocker remains open. Neither record establishes whether Nexia itself closed or why the game made that read.

The next diagnostic build preserves a caught Geometry Dash engine read in the local checkpoint before guest cleanup. If a full report completes, its event list can also show whether the main guest worker registered a window class or received a window handle through Nexia after entering the executable. These markers carry no class names or handle values. A missing marker leaves that operation unconfirmed.

Source review found that the x64 first-chance observer could terminate the main guest thread before native DLL exception handlers ran. Guest-handled access violations now continue inside guarded startup and entry. The remaining terminal report distinguishes read, write and execute faults, including whether the faulting instruction was inside the mapped game executable. Two 0.1.2.13 runs now show repeated reads outside the known main image, and a third ended without exit evidence. On 0.1.2.14 a read fault was attributed to an instruction in the launcher. Another session ended without an exit record. The revised crash observer bounds its instruction reads. If guest threads cannot be confirmed stopped, Nexia keeps their image mapped and offers recovery in a fresh launcher process. Windows fixtures cover both paths. The game and host failure remain open on Series X. [Compatibility report](COMPATIBILITY.md#geometry-dash-launch-report)

A 0.1.2.28 Series X report confirms the x64 guest obtained a window handle before the game-engine read fault and before its first recorded frame. The player observed that Nexia closed as well. The inbox has no separate host exception for this session. Keep host recovery and game startup open independently.

## Hardware baseline test #001 follow-ups

[Half-Life control issue](#hl-001--virtual-mouse-first-controller-behavior) · [Keyboard-settings crash](#hl-002--crash-on-opening-keyboard-settings) · [Frame-rate validation](#hl-003--frame-rate-validation)

## Hardware baseline test #003 follow-ups

Half-Life 2’s campaign, audio, controller input, settings, and binding changes worked in the user report. The estimated 120 FPS was unmeasured, and couch co-op was unavailable. [Hardware baseline test #003](COMPATIBILITY.md#hardware-baseline-test-003)

### Input comparison and Steam Input

Upstream documented Half-Life 2’s 32-bit native controller path through SDL2 and XInput with the `builtin-off` profile. Its tracked title config defaults to `builtin-wasd`. Garry’s Mod’s tracked x64 config now defaults to `builtin-gmod`, and its upstream write-up describes the keyboard and mouse remap and an HTML title menu hosted in CEF. The active profile and input path in either reported Series X run still need verification. Compare profile selection, XInput visibility, menu focus, and delivery of controller or remapped events before assigning a cause to NXP-GMOD-001. [Half-Life 2 native input notes](docs/writeups/x86-native.md) · [Half-Life 2 title config](corpus/titles/hl2.ghtitle.json) · [Garry’s Mod input notes](docs/writeups/source-on-d3d9on12.md) · [Garry’s Mod title config](corpus/titles/garrysmod.ghtitle.json)

The x64 shim stubs most `ISteamInput` operations. The x86 loader has a limited `SteamInput006` implementation for one controller and a title-specific action map. Official Steam Input integration, import of user configurations and community layouts, independent action mapping, and in-game profile editing are open work for the Nexia PC Universal Input Engine. [x64 exports](corpus/shims/steam_api64.def) · [x86 input implementation](src/loader/x86/gh_x86_beds.h) · [Development backlog](ROADMAP.md#development-backlog)

### Performance and couch co-op

- Establish reliable gameplay FPS and frame-time monitoring. Existing `FRAMEDT` diagnostics track present intervals. A user-facing measurement should distinguish game frame cadence, display refresh, and repeated frames. [Present timing code](src/loader/guest_loader.cpp)
- Investigate Synergy as the first Half-Life 2 campaign couch co-op target. Check local player support and input and view separation. Preserve the vertical split default, selectable horizontal split, equal aspect-correct viewports, and adaptive 120/60 FPS targets as acceptance requirements. [Development backlog](ROADMAP.md#development-backlog)

## v0.1 qualification

- The v0.1 Linux build and host checks passed in the implementation workspace. GitHub returned HTTP 403 when that workspace tried to publish the branch. Windows resource generation, packaging, and signing still need a successful Actions run.
- The three initial user-reported hardware tests are complete. The exact signed v0.1 artifact still needs verification for install, signer trust, launcher activation, and representative x64 and x86 guest behavior. [Initial hardware results](COMPATIBILITY.md) · [v0.1 smoke test](COMPATIBILITY.md#series-x-smoke-test)
- The package keeps the upstream identity and publisher. A pre-existing Greenhouse install makes test deployment an update of the same package family. An uninstall deletes app data, including local saves and sign-in state. Use a test installation and follow the upstream update guidance. [Deployment documentation](docs/deploying.md#update-do-not-uninstall)
- The package relies on upstream's signed feed for separately delivered content and the Steam add-on. Feed availability, device-side fetching from Valve, and licensed game access are separate from the MSIX build.
- The checked-in upstream launcher manifest reports `0.0.956.0`, while its compatibility dataset includes upstream observations through `0.0.1007.0`. The v0.1 staged build validates against its own manifest. The host-only checks validate the data independently of the version.
- The v0.1 candidate uses the upstream release profile. Disk diagnostics and the command channel are disabled in that profile. Use the Device Portal registration result and observable behavior as initial smoke evidence.

## Upstream dependency gaps

| Missing clean-checkout input | Baseline handling |
|---|---|
| `gen_steamdef.py` | Builds the launcher shim with the tracked export definition. The out-of-tree generator remains a dependency of the legacy build and shim workflows. |
| `wdp.py`, `ghpad_launcher.py`, `ghinput.py`, optional `wdp_relay.py` | Only required by legacy automation and diagnostic tools. CI stages and signs the package without a console. |
| `resources.pri` and handwritten stage | Linux creates a fresh stage from source and Windows generates the resource index. |
| Windows SDK/CRT, WDK headers, VC++ and DXC redistributables, MSIX build tools, upstream signing private key | The v0.1 build fetches pinned vendor inputs and generates its own short-lived test certificate. The upstream private key remains with upstream. |
| Valve DLLs, Sony PSPC runtime, game-derived shader corpus | Excluded from the distributed payload. Upstream runtime fetching and user-supplied game paths apply where supported. |
| BoxedWine, Wine, Steam add-on zlib build, `run286.py`, `_wavectl/`, `_runargs50.txt`, and the Windows trace VM | Separate upstream tests and research builds. See [the toolchain reference](docs/reference/toolchain.md) for their input requirements. |

Upstream UWP memory and API limits, driver shader-model limits, title-specific omissions, and security boundaries remain relevant. [Known limits](docs/reference/known-limits.md) · [Security model](docs/security.md)
