# Nexia PC development backlog

This backlog coordinates concurrent v1.0 work on Xbox Series X Developer Mode.
Test results are user-reported unless explicitly marked reproduced. Stable
gameplay takes priority over peak frame rate, and no untested feature may be
described as working.

## Delivery model

The **v0.1 reproducible build** remains the stable-baseline lane and release
foundation. It is no longer a global blocker for independent research, host-testable
components, interface contracts, dashboard prototypes, or feature-flagged modules.

- Keep `main` buildable and use short-lived feature branches for isolated work.
- Put incomplete or experimental behavior behind disabled-by-default feature flags.
- Define shared interfaces before multiple workstreams depend on them.
- Merge only after the relevant host tests pass; batch console-dependent changes into
  consolidated experimental builds.
- Collect related failures in one diagnostic export and group them by underlying cause.
- Preserve existing Greenhouse behavior unless a reviewed, tested change intentionally
  replaces it.

## P0 lanes

### Stable baseline — v0.1 reproducible MSIX and CI/CD

- [ ] Reproduce a clean launcher build using the documented toolchain and prerequisites.
- [ ] Make `toolchain/check-launcher.sh` pass from a clean checkout.
- [ ] Complete a pack-only build without touching a console.
- [ ] Record package version, source commit, toolchain versions, and artifact hash.
- [ ] Document or remove machine-specific assumptions and missing helper scripts.
- [ ] Add CI gates for cheap host tests, validation, compile checks, and packaging where
  licensing permits.
- [ ] Keep credentials, proprietary binaries, Valve runtime files, and game content out
  of the repository and build artifacts.

### Centralized diagnostics and Export All Diagnostics

- [ ] Define a versioned diagnostic event/envelope contract shared by loader, launcher,
  input, graphics, memory, configuration, and compatibility components.
- [ ] Collect crashes, missing APIs, input failures, memory errors, GPU errors,
  configuration failures, and compatibility problems.
- [ ] Add an **Export All Diagnostics** action that produces one bounded ZIP containing
  a manifest, relevant logs, crash summaries, configuration metadata, and test context.
- [ ] Redact credentials, authentication tokens, sign-in material, unnecessary personal
  information, and user-content paths before export.
- [ ] Preserve last-error semantics and avoid unsafe allocation or locking in fault paths.
- [ ] Add host-side tests for scrubbing, ZIP path safety, size caps, partial writes, and
  schema compatibility.

### Garry's Mod gameplay blocker — `NXP-GMOD-001`

- [x] Record the player’s follow-up with zero add-ons: Garry’s Mod reached gameplay and the Keyboard tab accepted controller rebinding. [Hardware report](COMPATIBILITY.md#series-x-follow-up-with-workshop-add-ons-disabled)
- [ ] Compare the active Garry's Mod input path with Half-Life 2's working path.
- [ ] Trace Source input handling, SDL, XInput, Raw Input, focus, and virtual-mouse event
  delivery without treating any investigation target as a confirmed cause.
- [ ] Restore controller-driven title-screen/menu navigation and entry into gameplay.
- [ ] Re-test with Workshop add-ons enabled and measure frame times. Test public server discovery separately from joining a server.

## Parallel v1.0 feature lanes

### Dashboard, branding, and controller-only shell

- [ ] Define the Nexia PC visual identity without discarding required Greenhouse notices.
- [ ] Prototype the dashboard with the off-console UI renderer.
- [ ] Make every launcher and overlay flow operable without keyboard or mouse.
- [ ] Preserve a recovery path for diagnostics and experimental-feature rollback.

### Universal Input Engine and Steam Input compatibility

- [ ] Define reusable interfaces for device discovery, focus, player assignment, action
  sets, application profiles, player profiles, overlays, and diagnostics.
- [ ] Add native-feeling controller menu navigation, direct right-stick camera movement,
  native analog movement where supported, cursor hiding during gameplay, and an optional
  virtual-mouse fallback.
- [ ] Investigate official Steam Input integration and `ISteamInput` compatibility.
- [ ] Investigate supported import of Steam controller configurations and community
  layouts without bundling restricted SDK or service content.
- [ ] Build an independent Steam Input-style mapper for unsupported applications.
- [ ] Add an in-game controller configuration overlay.
- [ ] Preserve independent application-specific and player-specific bindings.
- [ ] Emit diagnostics for device discovery, selected profile, player assignment,
  delivery path, focus target, and dropped/translated events without personal data.

### Half-Life and Half-Life 2 preservation

- [ ] Reproduce the Half-Life settings crash and identify the exact control/value and
  diagnostic signature.
- [ ] Preserve Half-Life campaign save/load, movement, camera, audio, and stable reported
  60 FPS behavior while input changes are developed.
- [ ] Preserve Half-Life 2 campaign, graphics, audio, working controller input, settings,
  and rebinding while shared systems change.
- [ ] Do not record Half-Life 2's estimated 120 FPS as verified until measured telemetry
  exists.

### Local multiplayer, isolation, and split-screen

- [ ] Investigate Synergy as the first Half-Life 2 campaign couch co-op target.
- [ ] Define per-instance process, filesystem, registry, save, audio, focus, input, and
  lifecycle isolation.
- [ ] Route one independent controller/profile to each player instance.
- [ ] Default to vertical split-screen and allow a per-game horizontal selection.
- [ ] Produce equal, aspect-correct viewports without stretching or distortion.
- [ ] Add synchronized start/stop, crash containment, and consolidated diagnostics for
  both instances.

### Memory, storage, graphics, mods, and performance

- [ ] Research Xbox-swap integration boundaries and container-safe paging behavior.
- [ ] Prototype LZ4 compression for eligible cold-memory data with bounded CPU and memory
  overhead.
- [ ] Define intelligent SSD paging policy, quotas, cleanup, corruption recovery, and
  diagnostics without treating console-wide free memory as app allocation capacity.
- [ ] Preserve PC graphics settings and documented mod support while adding profile and
  split-screen isolation.
- [ ] Implement reliable FPS and frame-time monitoring that distinguishes guest render
  rate, host presentation rate, frame pacing, and per-viewport cost.
- [ ] Target 120 FPS only when sustained measurements support it; fall back cleanly to a
  stable 60 FPS target.

## Completed discovery — initial game baselines

- [x] Test #001: Half-Life on Xbox Series X Developer Mode.
- [x] Test #002: Garry's Mod on Xbox Series X Developer Mode.
- [x] Test #003: Half-Life 2 on Xbox Series X Developer Mode.

These checkboxes mean the user-reporting pass is complete. They do not mean the
results have been independently reproduced.

## Consolidated development cycle

1. Select several independent issues whose interfaces and owners are clear.
2. Implement on isolated branches with feature flags and host tests.
3. Run the cheap regression set, compile checks, dataset/config validation, and
   component-specific tests.
4. Merge compatible changes into a combined experimental candidate.
5. Export one test manifest describing commit hashes, flags, title configs, and expected
   observations.
6. Perform the smallest practical number of Xbox install/test cycles.
7. Export all diagnostics once, triage failures by shared cause, and update the issue
   tracker with reproduced evidence.
8. Promote only changes that preserve the stable baseline and pass the required
   regression matrix.

## Completion and reporting rules

An item is complete only with source changes, applicable host-side checks, and console
evidence for behavior that can only be exercised on Xbox. Progress reports must list:

- completed work and the evidence supporting it;
- active branches/workstreams and their owners;
- tests run and exact results;
- blockers grouped by underlying cause;
- the next combined experimental build and its Xbox test scope.

Unverified estimates, research targets, and expected behavior remain explicitly labeled.
