# Parallel workstreams

What this covers: the coordination model for developing Nexia PC v1.0 features
concurrently while keeping a known-good baseline and batching Xbox validation.
This is a plan, not evidence that any listed capability is implemented or works.

## Operating model

The reproducible **v0.1** build remains a P0 workstream and the reference point for
regressions. It is not a global prerequisite for modules that can be designed,
built, and host-tested independently. A workstream may proceed when its interface
dependencies are versioned or mocked and its incomplete paths are disabled by
default.

The stable baseline branch accepts only reviewed changes that pass the applicable
host checks and do not enable an unverified console path by default. Experimental
work is integrated behind feature flags before it enters a combined Xbox test
build. No user report, host result, estimate, or expected behavior is promoted to a
verified console result.

## Workstream lanes

| Lane | Scope | Primary boundaries | Initial deliverable |
|---|---|---|---|
| `build` | Reproducible MSIX builds and CI/CD | Toolchain, packaging, signing inputs, artifact metadata | Clean pack-only recipe with source revision, package version, and hashes |
| `shell` | Dashboard, branding, and controller-only platform operation | Launcher view-models, theme/layout contracts, navigation actions | Host-renderable dashboard shell with controller focus rules |
| `input` | Universal Input Engine, Steam Input compatibility research, profiles, overlays | Versioned device/action/profile API; no Steamworks SDK | Host-tested routing core plus per-application and per-player profile schema |
| `titles` | Half-Life settings crash, Garry's Mod input/menu, Half-Life 2 preservation | Per-title data and shared input/diagnostic interfaces | Reproduction matrices and narrowly scoped fixes behind title flags |
| `local-mp` | Two-player local multiplayer, guest isolation, split-screen | Instance, player, viewport, audio, storage, and input-routing contracts | Isolation prototype and aspect-correct compositor test fixture |
| `memory` | Xbox-swap, LZ4 compression, and intelligent SSD paging research | Pager policy, storage budget, telemetry, recovery contract | Bounded host simulation and feasibility evidence; no default enablement |
| `diagnostics` | Crash, API, input, memory, GPU, configuration, and compatibility collection | Versioned event envelope, scrubber, archive manifest | Redacted `Export All Diagnostics` ZIP built from synthetic fixtures |
| `graphics-mods` | PC graphics settings, mod support, and compatibility preservation | Title settings, overlay/mod APIs, package policy | Schema and regression fixtures with no game content or hosted mods |
| `performance` | Frame-time monitoring and optimization | Present telemetry, target policy, split-screen load metrics | Reliable FPS/frame-time capture and adaptive 120/60 policy prototype |

Each lane owns its implementation and tests. Cross-lane behavior is negotiated in
the shared contracts below rather than by directly reaching into another lane's
state.

## Shared interface contracts

Define these seams before parallel implementations depend on them. Schemas use a
versioned string and tolerate unknown keys unless safety requires rejection.

| Contract | Producers | Consumers | Required properties |
|---|---|---|---|
| Build identity | `build` | Every lane, diagnostics | Source revision, package version, enabled feature flags, reproducible artifact hash |
| Diagnostic event | Every lane | `diagnostics`, test reports | Category, severity, monotonic time, subsystem, stable code, bounded fields, redaction state |
| Input device/action | `input` | `shell`, `titles`, `local-mp` | Stable device IDs local to one run, player slot, focus target, analog values, action phase |
| Profile | `input` | `shell`, `titles`, `local-mp` | Versioned per-application and per-player bindings, deterministic precedence, optional virtual mouse |
| Guest instance | `local-mp` | `input`, `graphics-mods`, `diagnostics` | Instance identity, storage namespace, window/focus target, player ownership, lifecycle state |
| Viewport | `local-mp` | `performance`, graphics | Equal allocation, source aspect, destination rectangle, vertical/horizontal layout, no stretch |
| Memory pressure | `memory` | Guest runtime, `performance`, diagnostics | Budget, committed bytes, pressure level, paging/compression action, failure reason |
| Title capability | `titles` | Dashboard, input, local multiplayer | Data-driven flags and defaults; no executable-name conditionals in implementation code |

Changes to a shared contract require a compatibility note, tests for old and new
producers where applicable, and review from every lane listed as a consumer.

## Feature flags

Incomplete or console-unverified behavior is off by default. Flags must:

- have one owner, documented default, expiry/exit condition, and diagnostic `CFG`
  evidence;
- fail closed to the stable path when configuration is missing or invalid;
- be selectable per title when behavior is title-specific;
- avoid changing persisted data irreversibly without a migration and rollback;
- be recorded in exported diagnostics and consolidated test reports; and
- be removed after the path is verified and becomes the supported default, or
  retired if the investigation fails.

Suggested families are `GH_NX_INPUT_*`, `GH_NX_LOCALMP_*`, `GH_NX_MEMORY_*`,
`GH_NX_DIAG_*`, and `GH_NX_PERF_*`. Final knob names belong in
`docs/reference/knobs.md` when implemented.

## Branch ownership and integration

- Preserve `main` as the stable baseline branch. Do not develop several unrelated
  experiments in one branch.
- Name isolated branches `nx/<lane>/<short-topic>`, for example
  `nx/input/profile-schema` or `nx/diagnostics/export-zip`.
- Assign one active owner per branch. Record reviewers and affected contracts in
  the pull request or issue before implementation begins.
- Keep commits scoped to one lane or one explicit contract revision. A combined
  experiment is assembled by merging reviewed lane heads into a disposable
  `nx/integration/<batch>` branch, never by weakening the stable branch.
- Rebase or merge from the stable baseline before integration, resolve shared-file
  conflicts with the relevant lane owners, and rerun affected tests.
- Never commit credentials, signing keys, proprietary binaries, game content,
  personal data, or logs that have not passed the scrubber.

## Test funnel and regression gates

Every change takes the cheapest applicable path first:

1. Pure component tests with generated or source-built fixtures.
2. IO tests under Wine and strict schema/config validation.
3. `toolchain/check-launcher.sh` and relevant UI/web render harnesses.
4. Pack-only MSIX build with recorded source revision, version, flags, and hash.
5. Combined integration regression across every lane in the batch.
6. One planned Xbox installation for the surviving batch.

An integration batch is eligible for console testing only when:

- all affected host tests pass and a deliberately broken test has been observed to
  fail for new test coverage;
- compatibility, title, and theme datasets validate;
- new diagnostic fields are bounded and scrubbed;
- stable defaults remain unchanged unless the batch explicitly tests a new
  default;
- the expected observations and rollback procedure are written before install;
- the regression matrix includes launch, controller-only dashboard operation,
  Half-Life, Garry's Mod, Half-Life 2, audio, settings, and clean exit as applicable;
  and
- untested capabilities remain labeled experimental or unavailable.

Stable gameplay takes precedence over the higher frame-rate target. Performance
acceptance requires measured frame times: attempt 120 FPS only where sustainable,
otherwise preserve a stable 60 FPS path.

## Xbox test batching

Use one consolidated test manifest per installation. It records the integration
commit, package hash, flags, title configurations, ordered scenarios, expected
diagnostic codes, and restoration steps. Group scenarios by the state they share
so a single install can cover multiple independent fixes without making failures
ambiguous.

The run should export one redacted diagnostics archive containing the build
identity, configuration, crashes, missing APIs, input/focus routing, memory
pressure, GPU/present errors, frame times, and compatibility outcomes. Credentials,
authentication tokens, short-lived sign-in URLs, network addresses, device or
account identifiers, and unnecessary personal information are excluded. A failure
is triaged by stable error code and underlying cause, not counted separately for
every symptom.

If a batch fails early, retain evidence for completed scenarios, split the failing
lane from the integration branch, and continue host-side work on unrelated lanes.
Do not repeat a console cycle solely to confirm information already present in the
exported archive.

## Permanent acceptance constraints

- Xbox Series X Developer Mode, with local execution and no streaming dependency.
- Controller-only operation throughout the supported platform flow.
- Vertical split-screen by default and per-game selectable horizontal layout.
- Equal, aspect-correct player viewports without stretching or distortion.
- Independent application-specific and player-specific controller profiles.
- Stable gameplay before FPS; measured 120 FPS when sustainable and stable 60 FPS
  otherwise.
- Existing Greenhouse compatibility remains covered by regression tests.
- The repository rules for Steam, proprietary files, game content, mods, DRM,
  credentials, personal data, and device access remain in force.

## Coordination and reporting

| Role | Responsibility |
|---|---|
| Codex | Primary implementation engineer: owns scoped code changes, host tests, integration preparation, and evidence-backed handoff |
| Work | Architecture, shared-interface design, technical planning, conflict review, and consolidated progress review |
| Mell | Ongoing research, dependency and feasibility investigation, source tracking, and prioritized issue/backlog maintenance |

Role names describe responsibilities, not evidence. A result is complete only when
the required test level has been run and recorded.

Use this consolidated progress report for each development cycle:

```markdown
## Nexia PC progress report — <date / batch>

### Completed
- <workstream>: <change> — evidence: <host/console test and revision>

### Active development
- <branch> — owner: <role> — flag: <name/default> — contract: <version>

### Test results
- Host: <commands and outcomes>
- Pack-only: <version, revision, artifact hash>
- Xbox: <not run, or manifest/run ID and observed outcomes>

### Blockers
- <underlying cause> — affects: <workstreams> — owner/next evidence: <...>

### Next integration batch
- Included branches: <...>
- Regression scope: <...>
- Expected console observations: <...>

### Untested or experimental
- <capability and exact evidence still required>
```

## First coordination actions

1. Establish the v0.1 build identity and document remaining reproducibility
   blockers without pausing independent interface and host-fixture work.
2. Version the diagnostic, input/profile, guest-instance, viewport, and memory
   pressure contracts.
3. Create lane branches and assign owners before implementation overlaps shared
   source files.
4. Build the diagnostics exporter and synthetic fixtures early so later workstreams
   produce one analyzable archive.
5. Prepare the first integration batch around controller routing, the Half-Life
   settings reproduction, Garry's Mod menu evidence, and Half-Life 2 regression
   preservation; do not claim fixes until Xbox results exist.
