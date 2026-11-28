# Nexia PC development coordination

Codex owns implementation and integration. Work owns architecture, technical planning, and review. Mell owns ongoing research, dependency investigation, and issue tracking. Record reviewed findings and decisions in this repository. The [roadmap](../ROADMAP.md#development-backlog) gives the priority and acceptance evidence for every active workstream.

## Branch ownership

| Branch | Implementation ownership | Scope |
|---|---|---|
| `nexia/stable-baseline` | Codex, pinned source reference | Greenhouse and the initial v0.1 build tooling at `6c55d9d`. Keep this reference available for comparison. |
| `nexia/v0.1` and `nexia/v01-build` | Codex, release engineering | Repeatable build inputs, staged payload integrity, signing, artifact evidence, and baseline regression. |
| `nexia/v1-diagnostics` | Codex, diagnostics workstream | Typed causes, automatic local crash capture, controller export, and privacy tests. |
| `nexia/v1-input` | Codex, input workstream | Semantic actions, independent binding storage, and controller-only navigation. |
| `nexia/v1-dashboard` | Codex, dashboard workstream | Feature-gated Nexia dashboard presentation, branding, and controller accessibility. |
| `nexia/v1-presentation` | Codex, presentation workstream | Split geometry, aspect fit, frame cadence, and refresh targets. |
| `nexia/v1-memory` | Codex, memory workstream | Spill codec, storage policy, and pager failure handling. |
| `nexia/v1-research` | Mell, research workstream | Steam Input, Half-Life and Source findings, Xbox-swap, Synergy and isolation, graphics and mods. |
| `nexia/v1-integration` | Codex with Work review | Cross-workstream contracts, combined regression, and experimental candidates. |

Branch names identify the local workstreams. Keep each branch's edits and test fixtures isolated. Bring reviewed changes into integration with their original commit history. Reserve changes to the stock build or pinned baseline for the build workstream.

## Shared contracts

| Boundary | Contract |
|---|---|
| Feature enablement | Use an explicit runtime switch or a compile-time opt-in. Missing switches retain the Greenhouse defaults. Publish the enabled switches with experimental build results. |
| Controller to application | Normalize pad samples into semantic menu actions. Keep application, player, and input context available to the binding resolver. The active UI owns its actions. Guest input remains available when the UI relinquishes ownership. Release synthetic state on profile, focus, or ownership changes. |
| Bindings and isolation | Store application and player binding records independently. Use an explicit player slot when routing input within a session. Keep save files, configuration, and guest lifetime scoped to their session before considering multi-instance execution. |
| Rendering and cadence | Return equal integer viewport regions. A split session supplies a common projection aspect so the compositor can fit both views without distortion and keep the rendered areas equal. Treat rendered guest frames, compositor presents, and display refresh as distinct measurements. Reduce the refresh target when stable frame pacing cannot be maintained. |
| Diagnostics | Producers report typed categories and causes. Keep aggregate counts bounded and keep the export schema versioned. Include only controlled fields in exports. Exclude raw logs, credentials, authentication tokens, paths, and unnecessary personal data. Use a deliberate controller action to export to local storage. |
| Pager | The loader owns residency and file I/O. The record policy selects an encoding, reports exact byte counts, and fails on invalid restore data. Keep raw records as a fallback. Evaluate compression by memory use, I/O amplification, and frame pacing together. |
| Test packages | Package identity stays on the established Greenhouse family. Associate the source commit, package version, signer, file digest, feature switches, and regression results with the experimental candidate. |

## Consolidated testing

1. Run each affected module’s host tests, then run `toolchain/nexia/test-integration.sh` and validate the staged launcher payload. The combined runner reports all suite failures in one pass. Exercise stock behavior and opt-in behavior where host tests cover them. Review stack, memory, and output bounds before combining runtime changes.
2. Produce an experimental MSIX only when the combined checks pass. Verify its signature, unpack it, and compare its payload. Use a separately labeled candidate. For in-place updates, stage the stable source as a rollback candidate with a higher package version than the experimental package and verify that the console trusts its signer. [Package identity and update rules](../BUILD.md)
3. Test the stable signed baseline first. Then run one experimental Series X Developer Mode pass for controller-only launcher and overlay flows, Half-Life settings, Garry’s Mod title screen and gameplay entry, Half-Life 2 campaign/audio/bindings, diagnostic export, and any enabled split/paging changes. Follow the [artifact-specific smoke protocol](../COMPATIBILITY.md#series-x-smoke-test).
4. Group collected failures by cause, record reproduction confidence, and fix independent issues together. Report completed work, active branches, tests run, blockers, and the next build or evidence needed. Mark reported observations and measurements separately from independently reproduced results.

Nexia PC targets local execution on Xbox Series X in Developer Mode. Preserve upstream compatibility and prioritize stable gameplay. The [project backlog](../ROADMAP.md#development-backlog) carries the split-screen, controller, and performance requirements.
