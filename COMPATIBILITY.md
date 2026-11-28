# Nexia PC compatibility reports

This document records hardware results reported by Nexia PC testers. These reports
are useful for planning and regression tracking, but they are not independently
reproduced results and do not replace the verified Greenhouse dataset in
`corpus/compat/compat.json`.

## Build milestone

The current build milestone remains **v0.1**. Reports in this document do not
change milestone scope or completion status.

## Hardware baseline test #001 — Half-Life

| Field | Reported result |
|---|---|
| Report date | 2026-11-28 |
| Platform | Xbox Series X Developer Mode |
| Title | Half-Life |
| Launch status | Successfully launched; partially playable |
| Frame rate | Reported 60 FPS |
| Audio | Working |
| Controller | Partial; relies heavily on virtual mouse navigation |
| Stability | Crashed while changing settings |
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
- Reproduce and diagnose the crash triggered while changing settings.

No loader version, diagnostic log, active configuration, or exact settings change
was supplied with this report. Those details are required before promoting the
result into the verified compatibility dataset or treating 60 FPS as independently
measured.

## Hardware baseline test #002 — Garry's Mod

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

## Hardware baseline test #003 — Half-Life 2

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
remains the gate before major implementation work.

## Initial baseline phase

The three initial user-reported game baselines are complete:

1. Half-Life — test #001.
2. Garry's Mod — test #002.
3. Half-Life 2 — test #003.

Their findings remain user-reported until reproduced with the required build and
diagnostic evidence.
