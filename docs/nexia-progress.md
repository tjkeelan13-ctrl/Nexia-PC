# Nexia PC development cycle 1

The v0.1 line and the concurrent v1.0 workstreams share a pinned source reference at `6c55d9d` on `nexia/stable-baseline`. The three original hardware reports are preserved. The [v0.1 criteria](../ROADMAP.md#v01--greenhouse-baseline) still require an identified signed MSIX and an artifact-specific Series X run.

## Completed work and active development

| Workstream | Completed in this cycle | Next evidence or implementation |
|---|---|---|
| v0.1 build and CI | Added deterministic PE linking and SHA-256 verification between Linux staging and Windows packaging. `1884730` on `nexia/v0.1` and `nexia/v01-build`. | Publish the build branch with workflow write access, run Windows PRI generation, pack and sign, then qualify the artifact. |
| Central diagnostics | Opt-in automatic counters for handled guest crashes, missing API stubs, input setup, memory, GPU, configuration, and compatibility. Controller export writes `LocalState/NexiaDiagnostics.zip` after confirmation. `1265a8d`. | Test navigation and export on Series X. Add selected missing producers and investigate safe capture across fatal process termination. Process counters currently reset on restart. [Export scope and usage](reference/diagnostics.md) |
| Dashboard and controller-only input | Opt-in Nexia branding and controller navigation pilot for the in-game Input settings hub. Independent application and player profile files support alternate menu bindings. `8c8e386` and `65d8aae`. | Test default and opt-in paths on Series X. Extend the pilot to other UI flows, second-player routing, and in-game profile editing. [Launcher input](launcher/input.md) |
| Split-screen and performance | Host-tested equal viewport geometry with aspect fit, fresh-frame cadence measurement, and adaptive 60/120 FPS selection. `4ece1b1`. | Connect the compositor and real guest frame IDs. Prove session and controller isolation with fixtures before combining real instances. Validate frame targets and display mode on console. [Presentation contract](architecture/nexia-presentation.md) |
| LZ4 and SSD paging | Bounded LZ4 codec and spill record selection with raw fallback. The decoder is shared with shader baking. `cc93285`. | Address partial-granule offsets and invalid-restore publication before connecting LZ4 to the pager. Measure CPU cost, write volume, and frame pacing on console. [Paging contract](architecture/nexia-spill.md) |
| Game regressions, Steam Input, Xbox-swap, graphics and mods | Source comparison and investigation plan for Half-Life settings, Garry’s Mod input, and Half-Life 2 regression, plus Steam Input, supported layout import, Synergy, Xbox-swap, graphics settings, and mods. `8678eb4`. | Capture the exact Half-Life settings failure and compare the two Source titles on an identified artifact. Verify supported Steam layout mechanisms and Synergy local-player feasibility. Xbox-swap needs a project or API reference. Verify graphics settings and mod recovery with existing owned content. [Research findings](nexia-v1-research.md) |

The integrated feature flags are `gh_nexia_dashboard.txt`, `gh_universal_input.txt`, and `gh_nexia_diagnostics.txt`. Each is off by default and requires a launcher-local value of `1` or the corresponding environment setting. Title configs cannot enable these experiments. [Flag documentation](reference/knobs.md)

## Verification

- Two independently staged local v0.1 builds with LLVM 19.1.7 produced identical SHA-256 inventories across 85 files. The verifier rejected a modified launcher binary.
- The integration gate passed six suites. It covers baseline data and components, diagnostics ZIP and privacy, menu actions and binding scope, dashboard labels, presentation, and the spill codec.
- The extended x86 differential run passed 11,839 checks and the relocated PE32 fixture returned the expected value. The diagnostics review also verified the export’s CRC and fixed schema and exercised 6,000 concurrent counter updates.
- The combined Xbox launcher cross-built from `1c5eb1c` as experimental version `0.1.1.0`. Its unsigned stage passed the 85-file inventory and PE architecture checks. Workflow and PowerShell syntax checks also passed.

## Blockers and next hardware pass

GitHub still returned HTTP 403 on a baseline push dry run. Windows packaging and signature verification and both Series X passes remain pending. Once the baseline MSIX is verified, use the [consolidated testing sequence](nexia-development.md#consolidated-testing) to test the stock baseline and one experimental candidate. Keep build provenance and Xbox observations with the results.
