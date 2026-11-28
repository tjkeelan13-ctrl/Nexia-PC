# Nexia PC roadmap

## v0.1 · Greenhouse baseline

**Status** · In progress. The Linux launcher build and payload checks pass locally. Hosted signing and Xbox Series X qualification are pending.

| Acceptance criterion | Evidence |
|---|---|
| Traceable upstream base with original licensing and attribution | Commit `ecc0acaf615bf69960cc2adf3fa815bd13f294e6` and [architecture audit](ARCHITECTURE.md) |
| Repeatable clean-checkout build with pinned vendor inputs | [Build procedure](BUILD.md), passing Linux staging job and package inventory |
| Verified signed x64 MSIX available from GitHub Actions | Successful Windows packaging job with MSIX, public signer certificate, SHA-256, and corresponding source |
| Install and activate the artifact on Xbox Series X Developer Mode | Signed-in user sees the expected package version registered and opens the launcher |
| Preserve inherited functionality | Record the [Series X smoke results](COMPATIBILITY.md) for the same artifact |

Record the commit, package version, SHA-256, console model and OS build, test date, and observed results before marking the milestone complete. Use the same candidate for the whole smoke run. Report any missing dependency or regression in [KNOWN_ISSUES.md](KNOWN_ISSUES.md).

## Concurrent v1.0 development

Independent implementation, fixtures, and research proceed in parallel. v0.1 qualification stays open until the signed baseline passes its Series X smoke test. Keep a stable source reference and combine experiments only after their host regressions pass. Record the exact build and enabled flags for hardware testing. [Development coordination](docs/nexia-development.md)

### Development backlog

The three initial user-reported game tests supply the compatibility baseline. Priorities apply within the active workstreams. **P0** covers build and gameplay blockers. **P1** covers shared infrastructure and regression work. **P2** covers feature development and feasibility work that can proceed independently. [Hardware baseline reports](COMPATIBILITY.md) · [Known issues](KNOWN_ISSUES.md)

| Priority | Workstream | Acceptance evidence |
|---|---|---|
| P0 | Reproducible MSIX and CI/CD | Compare unsigned payloads from clean stages. Verify the signed MSIX and download metadata on Windows. Qualify the same artifact on Xbox Series X. |
| P0 | Garry’s Mod input | Reproduce [NXP-GMOD-001](KNOWN_ISSUES.md#nxp-gmod-001) against the Half-Life 2 comparison. Trace controller, focus, and menu events. Enter gameplay through controller navigation with the optional virtual mouse off. |
| P1 | Centralized diagnostics | Group crashes, missing APIs, input failures, memory errors, GPU errors, configuration failures, and compatibility problems by cause. Verify the controller-accessible local ZIP export and its privacy contract. Track automatic crash capture and any reporting transport as distinct capabilities. |
| P1 | Universal Input Engine and controller-only operation | Route semantic menu and gameplay actions without double delivery. Support controller navigation, direct right-stick look, native analog movement where supported, and hidden cursor in gameplay. Keep virtual mouse as an opt-in fallback. Verify launcher, dialogs, overlay, settings, and game return without a keyboard or mouse. |
| P1 | Independent bindings and controller overlay | Persist application and player bindings independently across restarts. Configure bindings in-game and preserve stock profile behavior with the feature disabled. |
| P1 | Steam Input and layouts | Investigate official integration and `ISteamInput` interface compatibility and supported imports of user or community layouts. Develop independent Steam Input-style action mapping for unsupported applications. Follow the repository’s [Steamworks SDK rules](AGENTS.md#hard-rules). |
| P1 | Half-Life settings crash | Reproduce the reported settings crash, focusing the first pass on keyboard settings. Record the exact setting and action, classify the failure, and verify any fix through settings, gameplay, and relaunch. |
| P1 | Half-Life 2 compatibility | Protect campaign gameplay, audio, controller movement, settings, and rebinding with regression checks. Compare SDL2/XInput and profile behavior with Garry’s Mod. |
| P1 | Performance | Measure gameplay FPS, frame-time distribution, and present cadence independently of display refresh. Prioritize stability and frame pacing. Target sustained 120 FPS where supported and stable 60 FPS otherwise. |
| P2 | Nexia PC dashboard and branding | Verify the Nexia PC experimental dashboard, controller navigation, attribution, and access to settings and diagnostics. Preserve package identity for baseline updates. |
| P2 | Local multiplayer and instance isolation | Investigate Synergy first for Half-Life 2 campaign couch co-op. Verify independent controller routing, session state, saves/configuration, and rendering before trying two local instances in one process or adopting another supported isolation model. Use local execution. |
| P2 | Split-screen and aspect ratio | Verify a vertical divider with equal side-by-side viewports by default and a selectable horizontal divider with equal stacked viewports per game. Preserve each view’s aspect ratio and adaptive 120/60 FPS targets. |
| P2 | Xbox-swap research | Define the intended meaning and confirm the supported Developer Mode APIs and limits before connecting to memory or presentation work. |
| P2 | LZ4 and intelligent SSD paging | Verify byte-exact round trips, raw fallback, I/O failure behavior, and bounded memory usage before integration. Compare commit, SSD writes, paging stalls, and frame times under the same console workload. |
| P2 | PC graphics settings and mods | Preserve upstream options and user-acquired mods. Verify which settings can be exposed safely, retain per-title behavior, and test install and removal without bundling mod content. |
