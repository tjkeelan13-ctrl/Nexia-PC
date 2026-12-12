# Nexia PC compatibility reports

This document records hardware results reported by Nexia PC testers. These reports
are useful for planning and regression tracking, but they are not independently
reproduced results and do not replace the verified Greenhouse dataset in
`corpus/compat/compat.json`.

## Build milestone

The current build milestone remains **v0.1**. Reports in this document do not
change milestone scope or completion status.

## Single-package deployment after 0.1.2.102

The experimental renderer links its Visual C++ runtime statically. Host tests verified context creation, repeated swaps, frame orientation and the GLFW pixel test using just the three packaged graphics DLLs. Series X installation and gameplay remain unverified. For the next console update, leave the Device Portal dependency list empty. Keep any framework already installed for other apps. If testing a fresh console, record whether the MSIX registers and starts before installing anything else.

## December 12 follow-up on 0.1.2.100

The player submitted both reports from Series X Developer Mode. Neither report flagged a missing API. Both issues remain open.

| Title | Submitted report | Host evidence for the next build | Series X check |
|---|---|---|---|
| Half-Life | A native x86 assertion ended the session with code 3 after a frame. The player reports that entering Keyboard still crashes. The report cannot identify the menu. | Synthetic tests reproduced an empty Windows key label and recovered common key names. Guest runtime tests distinguish five caller groups while keeping unknown callers anonymous. | Enter Options → Keyboard, scroll, back out and reopen. If stable, change and restore one binding. |
| Geometry Dash | An x64 read fault in a game engine module followed window creation, before the first recorded frame. No declined context was recorded. | The player previously showed the standalone OpenGL test on Xbox. Synthetic Windows tests created real Mesa contexts, checked RGBA output across two sessions and verified D3D upload orientation and aspect fit separately. | Start from the library, check for the title screen and try one level if it opens. Report the last visible step if startup fails. |

## December 12 dashboard and Half-Life retest

- **User reports on Series X** include flashing, changing crops on Home, missing Portal artwork and a repeat exit when entering Half-Life’s Keyboard settings.
- **Private report summary** for Half-Life on 0.1.2.99 shows native x86, a presented frame, a CRT abort and exit code 3. No missing API was reported. This evidence does not establish which control or function triggered the abort.
- **Host evidence** includes a 300-frame Quick Play test that reproduced cache churn before the change. Four 300-frame runs after warm-up retained the covers and banners without repeated disk loads. Synthetic images exercise the same Direct2D cache, including app ID 400. The earlier 0.1.2.99 runtime failed a narrow label sizing test. The corrected runtime passes that test and mixed narrow and wide formatting cases.
- **Xbox retest pending**. With Portal in Quick Play or My pins, leave Home idle and switch between rows. Check that the cover stays visible and correctly proportioned. From a fresh Half-Life launch, enter Keyboard, move through the list, back out and reopen the tab. Only if the tab stays open, change one binding, apply it, restore it and check that leaving Options succeeds. Keep entry and save failures separate.

## Hardware baseline test #001

| Field | Reported result |
|---|---|
| Report date | 2026-11-28 |
| Platform | Xbox Series X Developer Mode |
| Title | Half-Life |
| Launch status | Successfully launched; partially playable |
| Frame rate | Reported 60 FPS |
| Audio | Working |
| Controller | Partial; relies heavily on virtual mouse navigation |
| Campaign | Movement, aiming, and campaign save/load work. |
| Stability | Opening keyboard settings crashes the game. |
| Evidence classification | User-reported; not independently reproduced |

### Follow-up targets

- Preserve a stable 60 FPS baseline.
- Investigate whether 120 FPS is sustainable without reducing stability.
- Replace virtual-mouse-first input with integrated console-style controls.
- Support direct right-stick camera movement and native analog movement where the
  game supports it.
- Support controller-based menu navigation and hide the mouse cursor during
  gameplay.
- Keep the virtual mouse available as an optional fallback.
- Support independent, customizable application and per-player input profiles.
- Reproduce the crash on opening keyboard settings and capture the loader version and crash location.

The loader version, diagnostic log, and active configuration are unknown. The reported 60 FPS remains unmeasured.

## Hardware baseline test #002

| Field | Reported result |
|---|---|
| Report date | 2026-11-28 |
| Platform | Xbox Series X Developer Mode |
| Build | Original Greenhouse |
| Title | Garry's Mod |
| Launch status | Executable launches and title screen renders |
| Progression | Blocked at the title screen |
| Frame rate | Untested |
| Audio | Working |
| Workshop | Subscribed addons load |
| Controller | Unusable |
| Gameplay | Untested |
| Evidence classification | User-reported; not independently reproduced |

### Compatibility assessment

This report demonstrates that the executable, title screen, audio path, and
Workshop addon loading can reach observable working states on the reported setup.
It does not establish playable status because unusable controller input prevents
the tester from leaving the title screen. Gameplay behavior and performance remain
unknown.

### Follow-up targets

- Resolve the P0 gameplay blocker tracked as `NXP-GMOD-001`.
- Provide integrated controller input and native-feeling menu navigation through
  the reusable Nexia PC Universal Input Engine.
- Investigate Source engine input handling, SDL, XInput, Raw Input, window focus,
  and virtual mouse event delivery without treating any of them as a confirmed
  cause.
- Re-test menu progression, gameplay, and frame rate after controller input becomes
  usable.

No loader version, diagnostic log, controller mapping, or input trace was supplied
with this report. The existing **v0.1** milestone remains unchanged.

### Series X follow-up with Workshop add-ons disabled

On December 3 the player reported that Garry's Mod entered gameplay and ran smoothly with zero add-ons. They opened the Keyboard settings tab and rebound controls using the controller. Their setup used A to shoot, confirm or click, and RT to jump. They reported reversed bumper scrolling and limited results in **Find Multiplayer Game**. Gameplay with add-ons, public server discovery, joining a server and measured FPS remain unverified. The player did not provide an exact package version for this session.

A separate private 0.1.2.21 summary reached a presented frame and ended without a recorded exit. It does not establish why the session ended or which controls, add-ons or menu the player used. [Garry's Mod issues](KNOWN_ISSUES.md#nxp-gmod-001)

A private report from Nexia PC 0.1.2.28 reached a frame and then recorded an interrupted session. It includes no exit code or menu action. The player also reported vibration or judder when moving and looking simultaneously in FPS games. Record the title, active profile, direction of each stick, and whether the game was showing a menu when checking this again.

### Moving and looking at the same time

The December 11 Series X report names Half-Life as the reference for how aiming should feel. In other games, the player described uneven camera motion, particularly when moving in the opposite direction to the camera turn. The report did not identify the affected game or its active player profile.

A Windows host replay held both sticks for one second. Before the change, the Half-Life 2, Portal and generic WASD presets dropped the smaller axis of a diagonal look and turned four times farther at 120 input samples per second than at 30. The revised presets reproduced Half-Life’s movements sample by sample with the left stick centred, strafing in the same direction or strafing in the opposite direction. These sample rates measure input processing. The Xbox comparison inside the games remains open.

For a console comparison, start in gameplay facing a fixed landmark. Hold the right stick at a steady, shallow angle. Move the left stick left, release it, then move it right while keeping the right stick steady. Repeat with the right stick pointing the other way. Watch for a change in turn direction, pauses or jumps when the strafe changes. Record the game and layout if it happens. Each game can set its own sensitivity and field of view.

## Hardware baseline test #003

| Field | Reported result |
|---|---|
| Report date | 2026-11-28 |
| Platform | Xbox Series X Developer Mode |
| Build | Original Greenhouse |
| Title | Half-Life 2 |
| Launch status | Launches successfully |
| Campaign | Gameplay works |
| Graphics | Reported to look good |
| Performance | Reported to feel smooth |
| Frame rate | Estimated near 120 FPS; unverified because no FPS counter was available |
| Audio | Working |
| Controller | Working |
| Settings | Working |
| Controller rebinding | Working |
| Couch co-op | Unavailable |
| Evidence classification | User-reported; not independently reproduced |

### Compatibility assessment

The report supports a user-reported single-player playable result on the tested
setup: campaign gameplay, audio, controller input, settings, and controller
rebinding all worked. The reported visual quality and smoothness are subjective.
The estimated 120 FPS is **not a verified measurement** and must not be promoted to
the verified compatibility dataset.

### Follow-up targets

- Add reliable FPS and frame-time monitoring before making performance claims.
- Compare Half-Life 2's working input path with the Garry's Mod path tracked by
  `NXP-GMOD-001`.
- Investigate official Steam Input integration, `ISteamInput` compatibility, and
  importing controller configurations and community layouts where supported.
- Provide an independent Steam Input-style mapping system for applications that
  cannot use official Steam Input.
- Support an in-game controller configuration overlay plus application-specific
  and player-specific bindings.
- Investigate Synergy as the first Half-Life 2 campaign couch co-op target.
- Preserve vertical split-screen as the default, selectable horizontal
  split-screen, equal aspect-correct viewports, and adaptive 120/60 FPS targets.

No diagnostic log, loader version, frame-time capture, or independently observed
FPS measurement was supplied. The existing **v0.1 reproducible build milestone**
still requires a signed candidate and artifact-specific smoke test. Independent development proceeds in parallel.

## Initial baseline phase

The three initial user-reported game baselines are complete:

1. Half-Life — test #001.
2. Garry's Mod — test #002.
3. Half-Life 2 — test #003.

Their findings remain user-reported until reproduced with the required build and
diagnostic evidence.

## Half-Life tram arrival on Xbox Series X

On December 11, a player reported reaching the end of the opening tram ride and being able to walk and look around while the guard or door stopped responding. Campaign progression was blocked at the station. The package version and save used for this specific occurrence are unknown. The sequence has not been independently reproduced.

An inbox report from build 0.1.2.93 also recorded a native x86 access violation (`0xC0000005`) after a frame was presented. Its fields identify neither a map nor an NPC. Earlier reports on the same build ended during Steam account confirmation before gameplay. Track those outcomes separately. [Tram investigation](KNOWN_ISSUES.md#hl-006--guard-or-door-stalls-at-tram-arrival)

## Half-Life session-end report

| Field | Reported result |
|---|---|
| Platform | Xbox Series X Developer Mode |
| Result | The launcher showed “Session Ended” for Half-Life. |
| Build and trigger | Unspecified. The legacy screen did not distinguish a clean exit, an error exit, or an unidentified termination. |
| Follow-up on Nexia PC 0.1.2.11 | The player saw “Game stopped during execution.” An opt-in report reached guest execution on the native x86 path and recorded a runtime failure without an exit code, exception code or missing-API flag. The specific stop and its relationship to the earlier keyboard settings crash are unknown. |

On 0.1.2.13 a native x86 report confirmed that the game called a missing import during execution. This build did not report its name. The player also saw Nexia PC close after Half-Life failed. There is no separate host exception in the inbox to identify that cause.

On 0.1.2.14 a report again reached native x86 guest execution. It identified a missing C runtime (CRT) import. The report contains no function name, exit code or exception code. Testing the signed package found that 232 of 234 declared x86 CRT exports failed to resolve. With the forwarding DLLs rebuilt, the same test resolved all 234 and executed a forwarded function. Half-Life still needs a Series X retest.

The private inbox later received a 0.1.2.18 native x86 Half-Life report with exit code 3 after a frame had been presented. It contains no separate host exception or evidence identifying a keyboard settings action.

After the 0.1.2.18 release, the player reported that Half-Life started on Series X and ran smoothly. Overwriting controller or keyboard bindings in the game still caused a crash. The player also confirmed trailer playback on game pages. They supplied no measured FPS or exact installed package number for this follow-up. Garry’s Mod is joining the next hardware test cycle.

A private 0.1.2.21 report recorded a presented frame and a native x86 exit with code 3. The report does not record which menu was open or whether Nexia itself closed. The controls overwrite remains a separate player-reported trigger.

The player liked the updated cursor but reported unexpected directional speed when jumping with RT and said the selected Half-Life profile appeared ineffective. The active game binds and the input sequence at the exit are unknown.

Two 0.1.2.24 Half-Life setup reports stopped before guest entry with `steam_setup_cache_contents`. Both managed runtime folders failed the directory-content check. Those records describe a different failure from the 0.1.2.21 guest exit and do not identify the files or folders that triggered the check. [Steam setup issue](KNOWN_ISSUES.md#nxp-steam-setup-001--steam-runtime-asks-to-retry-setup)

On 0.1.2.28, the private inbox received two native x86 Half-Life reports after a presented frame. One recorded an access violation (`0xC0000005`), and the other recorded exit code `3`. The player reported a crash opening **Settings → Keyboard**, a crash after **Quit**, and a separate quit attempt that froze and required an app reset. The reports contain no menu action or separate host exception, so individual reports cannot be assigned to those triggers. Keep the quit hang, quit crash and keyboard-settings crash as separate retest steps.

[HL-004](KNOWN_ISSUES.md#hl-004--half-life-session-ended)

## December 4 Series X retest on 0.1.2.36

The player reported the following behavior on Series X Developer Mode. The private inbox received one matching final report for each title on build 0.1.2.36. The reports have no menu actions, game content or raw instruction addresses.

| Title | Player observation | Private report | Host regression check |
|---|---|---|---|
| Half-Life | Controls worked. Hovering over **Keyboard** on the way to other settings repeatedly closed the game. | The native x86 guest presented a frame, returned status 3 and reported no missing API. | The previous package’s x86 C runtime failed a mixed narrow/UTF-16 label test. The corrected runtime passed that case, long labels, size queries and truncation tests. The menu action that produced status 3 remains unconfirmed. |
| Geometry Dash | Still closed on startup. | The x64 game registered a window class and got a handle, then hit a read access violation in game-engine code before a reported frame. | A client using the GLFW 3.1 window creation sequence lost its window pointer on build 0.1.2.36. The corrected loader delivered the creation parameter and returned that pointer on first focus. Rendering still needs an Xbox test. |
| Garry’s Mod | Closed partway through loading. | The x64 guest presented a frame, called an unresolved API and exited with status 1. This report identifies neither the import nor the loading step. | The public executable is in the game root. A source-built fixture verified loading libraries from a separate engine folder and finding a nested dependency beside the module that imports it. Add-on state in the console run is unknown. |

To adjust Half-Life controller sensitivity while playing, hold **Menu + View**, then open **Input settings → Sensitivity & options → Look / pointer speed**. Left and Right change the active mapping. In Half-Life’s own menus, click the right stick to engage the precision pointer. Moving past either horizontal edge wraps to the opposite side without moving through the intervening tabs. [Controller controls](docs/launcher/input.md)

## Geometry Dash launch report

| Field | Reported result |
|---|---|
| Platform | Xbox Series X Developer Mode |
| Launch | The game crashes immediately on launch. |
| Build and logs | Opt-in report from 0.1.2.11. The x64 guest reached execution and recorded access violation `0xC0000005`. No presented frame, exit code or missing API indicator was recorded. |
| Evidence | User-reported launch failure with a matching structured report. The failing instruction, dependency and game version are unknown. Independent Series X reproduction is pending. |

On 0.1.2.13 two opt-in sessions recorded matching x64 read access violations during guest execution. Neither reported a missing API or identified the instruction as inside the main game image. A third session was interrupted without an exit record. The Steam listing requires OpenGL 2.0. The package ships a probe DLL that declines OpenGL context creation. This is a known graphics gap. The reports do not establish which module faulted, whether the game reached context creation, or whether the install was incomplete. [Steam system requirements](https://store.steampowered.com/app/322170/Geometry_Dash/) · [Renderer support](docs/architecture/graphics.md)

On 0.1.2.14 Nexia closed after the player pressed Play. The inbox received one x64 read access violation (`0xC0000005`) at an instruction inside the launcher and one interrupted x64 session. Both reached guest execution. The reports lack a function name and independent evidence of why the launcher process ended.

The private inbox received another Geometry Dash report from 0.1.2.18. The x64 guest reached executable entry before a read access violation inside the launcher. This record contains no function name.

On 0.1.2.21, the x64 launch reached the call to the game's entry point and recorded a read access violation (`0xC0000005`). Site 371 in that exact signed package maps to Nexia's exception observer, `CrashObserverVehInner`. The report identifies the function handling the exception. The original game failure and the precise instruction are unknown. No presented frame was recorded. [Observer in the tested release](https://github.com/tjkeelan13-ctrl/Nexia-PC/blob/v0.1.2.21/src/loader/guest_loader.cpp#L49654)

Two 0.1.2.24 Geometry Dash reports reached the x64 guest's entry point before recording `0xC0000005` at an instruction in a game-engine module. Neither recorded a presented frame. The private reports identify a component category only. They contain no precise function or evidence identifying a graphics, input or installation cause.

The player subsequently reported a startup crash and a second attempt that stopped on saved-account sign-in after runtime repair. The installed build is unknown. At review, the newest Geometry Dash reports were the two from 0.1.2.24. The only identifiable Geometry Dash launch checkpoint was from 0.1.2.21. None can be matched to the two later attempts.

On 0.1.2.28, the player reported that pressing Play closed both Geometry Dash and Nexia. The private report recorded the game registering a window class and receiving a window handle before an x64 read access violation (`0xC0000005`) in game-engine code. It recorded no first frame. The report does not identify the failing instruction or explain the launcher closure.

On December 11, the player supplied Series X photographs from the standalone Nexia PC OpenGL Test. The screen reported a desktop OpenGL pass, a hardware D3D presenter, and shader model 6.0 or later. A second photo shows the expected green lower-left rectangle on a blue frame. This qualifies the synthetic software-rendered scene and its console presentation. The optional GPU test produced no visible result in that build. [OpenGL hardware test](https://github.com/tjkeelan13-ctrl/Nexia-PC/releases/tag/nexia-gl-test-v1.0.13.1)

In a follow-up Series X photo on December 11, the updated test displayed **Shader model 6.0 execution: passed**, **D3D adapter: hardware** and **Reported shader model: 6.0 or later**. This is a user-reported hardware pass for the probe’s D3D12 compute shader and its checked readback. The visible preview also shows the green square in the lower-left corner. Geometry Dash still needs a separate launch and first-frame test. [OpenGL Test 1.0.16.1](https://github.com/tjkeelan13-ctrl/Nexia-PC/releases/tag/nexia-gl-test-v1.0.16.1)

[NXP-GD-001](KNOWN_ISSUES.md#nxp-gd-001)

## Counter-Strike

The first launch target is the original GoldSrc Counter-Strike (Steam app 10). No Xbox run has been reported. For an owned copy, record whether the main menu opens, whether a local map presents a frame, and whether the game returns to the originating library selection on Quit. Leave multiplayer and performance ungraded until separately observed.

## CastleMiner Z

The player reports that a separate CastleMiner Z port ran on their Xbox. The Windows Steam release has no Nexia PC hardware result yet.

## Series X smoke test

Use the exact signed artifact and certificate documented in [BUILD.md](BUILD.md). Keep the resulting test record free of account details, addresses, device identifiers, credentials, and unredacted logs.

| Check | Expected evidence | v0.1 result |
|---|---|---|
| Install in Developer Mode | Enable Device Portal on the Series X, sign in on the console, and install the MSIX using the portal's app manager. Supply the matching public certificate if the portal offers a certificate field. Record any trust or registration error. Confirm the expected version of `Greenhouse.Launcher` registers to the signed-in user. | Pending |
| Activate and navigate | Start Greenhouse Launcher. Check the library, controller navigation, themes, and in-game overlay. Close and reopen the app once. | Pending |
| x64 guest | Launch an owned, unprotected x64 title or a source-built fixture. Confirm rendered frames, input, audio where present, return to launcher, and a successful relaunch. | Pending |
| x86 guest | Repeat with an owned, unprotected 32-bit title or source-built fixture. Check graphics, input, and the guest's save or file round trip where available. | Pending |
| Upstream package and Steam path | Confirm the package list loads. Where the upstream Steam add-on is available, install it, restart when prompted and test sign-in and owned-library access on a dedicated test account. | Pending |

For the experimental `steam-library` profile, check startup with an empty test profile and an internet connection. Confirm the launcher shows a scannable Steam QR code before opening Packages. Check **B** to skip, then relaunch and approve the code in the Steam mobile app. On a subsequent in-place update, confirm the existing account opens its owned library without another scan. Where the full Steam package was already installed, check that only one sign-in flow appears. Keep QR codes, account details and credentials out of test captures. Series X results for this profile are pending.

### Library update hardware checks

| Check in one Developer Mode session | What to record |
|---|---|
| Start two owned game installs and return to Installed. Open one transfer, then play a different installed title. | Both tiles advance independently. The foreground progress screen closes when its game finishes. Reopening the library shows the correct Play or Resume action for each title. |
| Turn the active controller off and on at the dashboard and during gameplay. | Confirm the launcher and guest regain input and no button or stick direction stays held. |
| Open an owned Steam title page and scroll below the playtime and Play button using the D-pad. | During a download, play a trailer, press A to expand and B to return. Check the elapsed time, the total length when available, continued playback and download progress on return. |
| Run **Verify files** on Geometry Dash installed by the earlier build, then attempt one launch each of Geometry Dash and Half-Life. | Record verification and game outcomes separately. If a guest fails, check whether the launcher still responds using the controller. |
| Launch from a dashboard tile and quit in the game. Repeat from a searched library row. | Confirm each clean exit returns to its own origin and selection. Test the error-report screen separately. |
| Restart Nexia with a previously prepared Steam runtime. | Check that Home can be used during library refresh, valid cached libraries are reused, and the manual runtime repair is still available in Updates. |
| Move between Home and System at TV distance with D-pad edges, the left stick and the bumpers. | Confirm highlighted tiles and their labels remain readable and activate their indicated action. |
| Arm **Capture next launch** before playing a title that can close Nexia. | Record whether the initial checkpoint is acknowledged. If the launcher stays open after a game failure, send from the failure screen and confirm the inbox receipt. If it closes, check the privately received launch phase independently. |

These checks are pending on Series X.

Record the **source commit**, **MSIX version and SHA-256**, **console model and OS build**, **test date**, **fixture or title build**, and **observed result** for each row. Associate any failure with a specific package and test condition. For the console setup, install state, and user data locations, see [deploying to a console](docs/deploying.md). For further title checks, see the [upstream smoke matrix](docs/compatibility.md).
