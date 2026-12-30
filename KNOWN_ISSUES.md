# Nexia PC known issues

This document tracks Nexia PC issues and requirements discovered through tester
reports. Unless explicitly marked verified, entries are not independently
reproduced. The current build milestone remains **v0.1**.

## NXP-GMOD-001 — Garry's Mod controller input blocks gameplay

**Priority:** P0 — gameplay blocking

**Source:** Hardware baseline test #002

**Platform:** Xbox Series X Developer Mode

**Build:** Original Greenhouse

**Status:** User-reported; not independently reproduced

Garry's Mod launches, renders its title screen, plays audio, and loads subscribed
Workshop addons, but controller input is unusable. The tester cannot progress
beyond the title screen, so gameplay and frame rate remain untested.

### Investigation targets

The following are investigation targets, not confirmed causes:

- Source engine input handling.
- SDL controller and event handling.
- XInput discovery, polling, and player assignment.
- Raw Input registration and delivery.
- Guest window activation and focus.
- Virtual mouse movement, button, and menu event delivery.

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

## HL-002 — Crash while changing settings

**Source:** Hardware baseline test #001

**Platform:** Xbox Series X Developer Mode

**Title:** Half-Life

**Status:** User-reported; reproduction details required

The game reportedly crashed while settings were being changed. The exact setting,
loader version, active title configuration, and diagnostic log are not yet known.

### Investigation requirements

- Record the exact setting and old/new values that trigger the crash.
- Capture the loader version from the diagnostic header.
- Capture the relevant diagnostic tail after reproducing the crash.
- Re-test from a clean configuration to distinguish a persistent bad setting from
  a settings-menu or renderer failure.
- Verify that restarting after the crash restores a usable configuration.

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

## Follow-up observations through test release 0.1.2.109

Package and host results below are not Series X gameplay passes. The original Greenhouse baselines and the v0.1 reproducible build milestone remain unchanged.

| Area | Evidence and current status | Next acceptance check |
| --- | --- | --- |
| Half-Life tram intro | On Series X Developer Mode, the tester reported that the guard did not open the door at the end of the intro, and that the navigation change did not resolve it in the build tested. This is distinct from the Keyboard settings crash. The .109 package adds passive map and navigation observations; opening a graph file is not proof of NPC progress. | Confirm that the guard opens the door during normal play and that play continues. The optional post-tram chapter start is a workaround, not a pass. |
| Garry’s Mod input and idle stall | The original title-screen controller blocker remains open for its recorded baseline. Later packages target the public-branch launch path; a later Series X report also describes a freeze while the controller was idle. The report does not establish a physical disconnect or a cause. | Verify the public build reaches and plays Sandbox. Distinguish a neutral connected pad, an empty roster, provider error/backoff and an expired sample in host tests. Check responsiveness separately from continued presentation. |
| Steam QR | The .107–.109 test packages include reinstall and connection-recovery changes. A Windows test obtained a live QR challenge; this is not verification of sign-in on Series X. | Confirm QR generation and completed sign-in on Series X without another uninstall. |
| Geometry Dash startup | Earlier Series X reports show startup crashes. .109 addresses a reproducible OpenGL initialization problem in host tests; the original hardware fault is not attributed or confirmed fixed. | Confirm title startup on Series X and distinguish graphics initialization from the first rendered game screen. |

The [0.1.2.109 test release](https://github.com/tjkeelan13-ctrl/Nexia-PC/releases/tag/v0.1.2.109) honors the existing diagnostics sharing choice. Prefer passive observations over requested repeats. Missing telemetry is not proof of a failed upload or successful launch.

### Garry’s Mod passive telemetry follow-up

Automatic reports from the .109 Xbox test package show that the x64 game reached presentation. A later group of launch-failure reports recorded the same `steam_setup_cache_contents` gate, and presentation was observed again afterward. An interruption report did not include exit evidence. The reports do not establish a crash, corrupt cache, a failed sign-in, or whether the controller was idle. Successful presents are not proof that the game responded to input or reached playable Sandbox.

Investigate the launch gate separately from the idle stall. Use disposable host fixtures for cache readiness and controller-provider states; do not modify existing caches or accounts as part of diagnosis. Keep the compatibility status open.

Separate .109 observations captured a transient stall followed by resumed presentation, with a roughly 5.2-second presentation interval. The controller was reported connected; controller activity and in-game responsiveness were not measured. This does not identify the idle-stall cause or demonstrate playable Sandbox. In the host fixture, compare a stalled present stream with an unresponsive game update that continues presenting, and exercise pause/resume separately.

Subsequent passive observations from the same test version show two additional startup gaps (approximately five seconds each) followed by resumed presentation. A separate sustained segment averaged approximately 45.9 presents/s over 38 sampled minutes, without a measured present interval above 78 ms in that segment, then returned near 60. These are separate timing signatures; scene, simulation speed, input activity and responsiveness were not measured. Test both a long startup interval and a steadily advancing lower-rate stream with matched controller-provider states. Neither is proof of the reported idle-freeze cause or a stable-gameplay pass.
