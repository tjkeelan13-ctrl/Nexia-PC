# Known issues

## v0.1 qualification

- The v0.1 Linux build and host checks passed in the implementation workspace. GitHub returned HTTP 403 when that workspace tried to publish the branch. Windows resource generation, packaging, and signing still need a successful Actions run.
- The three initial user-reported hardware tests are complete. The exact signed v0.1 artifact still needs verification for install, signer trust, launcher activation, and representative x64 and x86 guest behavior. [Initial hardware results](COMPATIBILITY.md) · [v0.1 smoke test](COMPATIBILITY.md#series-x-smoke-test)
- The package keeps the upstream identity and publisher. A pre-existing Greenhouse install makes test deployment an update of the same package family. An uninstall deletes app data, including local saves and sign-in state. Use a test installation and follow the upstream update guidance. [Deployment documentation](docs/deploying.md#update-do-not-uninstall)
- The package relies on upstream's signed feed for separately delivered content and the Steam add-on. Feed availability, device-side fetching from Valve, and licensed game access are separate from the MSIX build.
- The checked-in upstream launcher manifest reports `0.0.956.0`, while its compatibility dataset includes upstream observations through `0.0.1007.0`. The v0.1 staged build validates against its own manifest. The host-only checks validate the data independently of the version.
- The v0.1 candidate uses the upstream release profile. Disk diagnostics and the command channel are disabled in that profile. Use the Device Portal registration result and observable behavior as initial smoke evidence.

## NXP-GMOD-001

**P0 · Gameplay-blocking · Open.** On Xbox Series X in Developer Mode, the user reported unusable controller input at the Garry’s Mod title screen on original Greenhouse. The player could not enter gameplay. Independent reproduction is pending and the cause is unknown. [Hardware baseline test #002](COMPATIBILITY.md#hardware-baseline-test-002)

### Investigation targets

| Area | What to check |
|---|---|
| Source input | Trace how the title-screen menu receives navigation and select commands. Check whether it consumes controller events, window messages, or events from the active Greenhouse remap. The tracked Garry’s Mod title config defaults to `builtin-wasd`. [Title config](corpus/titles/garrysmod.ghtitle.json) · [Upstream Source input notes](docs/writeups/source-on-d3d9on12.md) |
| SDL | Determine whether the reported game build uses SDL for controller input and, if so, which backend it selects and when it enumerates the pad. |
| XInput | Check whether the guest calls for capabilities and state, whether a pad is visible at startup, and whether the active remap masks the buttons or axes needed by the menu. [Controller profiles](docs/launcher/input.md) |
| Raw Input | Check for device registration and delivery of `WM_INPUT` and its payload when the guest uses Raw Input. [Window and input architecture](docs/architecture/window-input.md#raw-input) |
| Window focus | Check that the synthetic guest window gets activation and focus and that the menu’s window receives events when it is visible. [Window and input architecture](docs/architecture/window-input.md) |
| Virtual mouse | Trace **move**, **button down**, and **button up** from the pad remap through the guest message queue to the menu. Check the event target and coordinates. [Window and input architecture](docs/architecture/window-input.md) |
| Half-Life 2 comparison | Use the working Half-Life 2 report as a comparison case. Verify the active profile, controller enumeration and polling, and menu event delivery on both builds. [Half-Life 2 input comparison](#input-comparison-and-steam-input) |

Prioritize integrated controller support and native-feeling menu navigation through the reusable **Nexia PC Universal Input Engine**. Verify that the player can move menu focus with the D-pad or stick, confirm and go back with controller buttons, and enter gameplay with the virtual mouse disabled. Keep the virtual mouse available as an optional fallback. The signed MSIX and artifact-specific Series X smoke test remain the v0.1 build milestone. [Shared roadmap](ROADMAP.md)

## Hardware baseline test #001 follow-ups

These items come from the user-reported Half-Life run and await independent reproduction. Track them under the [shared roadmap](ROADMAP.md). The signed baseline and console smoke test remain the v0.1 build milestone.

### Console-style controls

The reported controller setup relies heavily on virtual mouse navigation. Provide an integrated console-style controller experience with:

- Direct right-stick camera movement.
- Native analog movement when the game supports it.
- Controller-based menu navigation.
- A hidden mouse cursor during gameplay.
- Independently customizable application and player input profiles.
- Virtual mouse navigation available as an optional fallback.

### Settings crash

Investigate the reported crash while changing settings. Capture the exact setting, the values before and after the change, whether the crash occurs when applying or saving, and the package and game versions. The trigger and cause are open.

### Frame rate

Preserve stable 60 FPS with working audio when evaluating changes. Confirm the reported 60 FPS with frame-time measurements, then investigate whether Half-Life can sustain 120 FPS on Series X. Record game frame rate and display refresh separately.

## Hardware baseline test #003 follow-ups

Half-Life 2’s campaign, audio, controller input, settings, and binding changes worked in the user report. The estimated 120 FPS was unmeasured, and couch co-op was unavailable. [Hardware baseline test #003](COMPATIBILITY.md#hardware-baseline-test-003)

### Input comparison and Steam Input

Upstream documented Half-Life 2’s 32-bit native controller path through SDL2 and XInput with the `builtin-off` profile. Its tracked title config defaults to `builtin-wasd`. Garry’s Mod’s tracked x64 config also defaults to `builtin-wasd`, and its upstream write-up describes the keyboard and mouse remap and an HTML title menu hosted in CEF. The active profile and input path in either reported Series X run still need verification. Compare profile selection, XInput visibility, menu focus, and delivery of controller or remapped events before assigning a cause to NXP-GMOD-001. [Half-Life 2 native input notes](docs/writeups/x86-native.md) · [Half-Life 2 title config](corpus/titles/hl2.ghtitle.json) · [Garry’s Mod input notes](docs/writeups/source-on-d3d9on12.md) · [Garry’s Mod title config](corpus/titles/garrysmod.ghtitle.json)

The x64 shim stubs most `ISteamInput` operations. The x86 loader has a limited `SteamInput006` implementation for one controller and a title-specific action map. Official Steam Input integration, import of user configurations and community layouts, independent action mapping, and in-game profile editing are open work for the Nexia PC Universal Input Engine. [x64 exports](corpus/shims/steam_api64.def) · [x86 input implementation](src/loader/x86/gh_x86_beds.h) · [Development backlog](ROADMAP.md#development-backlog)

### Performance and couch co-op

- Establish reliable gameplay FPS and frame-time monitoring. Existing `FRAMEDT` diagnostics track present intervals. A user-facing measurement should distinguish game frame cadence, display refresh, and repeated frames. [Present timing code](src/loader/guest_loader.cpp)
- Investigate Synergy as the first Half-Life 2 campaign couch co-op target. Check local player support and input and view separation. Preserve the vertical split default, selectable horizontal split, equal aspect-correct viewports, and adaptive 120/60 FPS targets as acceptance requirements. [Development backlog](ROADMAP.md#development-backlog)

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
