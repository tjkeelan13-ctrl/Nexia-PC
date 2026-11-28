# Centralized diagnostics contract

Status: proposed interface for Nexia PC; not implemented or independently verified.

This contract defines a common boundary for launch, input, graphics, memory, configuration,
compatibility, and crash diagnostics. Its first consumer is the planned **Export All
Diagnostics** action, which writes one bounded ZIP for a tester to review and share manually.
It does not enable automatic reporting. Existing opt-in crash reporting and its consent rules
remain unchanged; see [Crash screen and crash report](../launcher/crash-report.md).

## Goals and non-goals

The diagnostic system must:

- correlate independent subsystem failures from one run without requiring several Xbox installs;
- preserve the existing searchable text log while adding a versioned, machine-readable summary;
- collect enough build, configuration, input, memory, GPU, and crash context to group failures by
  underlying cause; and
- export only scrubbed, bounded data that excludes credentials and unnecessary personal data.

It must not collect or export credentials, authentication tokens, QR sign-in URLs, Device Portal
secrets, signing material, account names, network addresses, host names, device identifiers, game
content, executables, save data, or unbounded memory dumps. Export does not imply upload.

## Event envelope

New structured events use schema `nexia.diagnostics/1`. Breaking changes require a new schema
number; readers must ignore unknown keys. Each event has this bounded envelope:

| Field | Type | Meaning |
|---|---|---|
| `schema` | string | Always `nexia.diagnostics/1` for this version. |
| `run` | string | Random per-launch correlation value, regenerated at startup and scrubbed before export. It is not a device identifier. |
| `seq` | uint64 | Monotonic event number within the run. |
| `monoMs` | uint64 | Milliseconds from process start; never wall-clock time. |
| `category` | enum | One of the categories below. |
| `severity` | enum | `info`, `warning`, `error`, or `fatal`. |
| `code` | string | Stable, searchable class identifier such as `input.focus_lost`. |
| `source` | string | Bounded subsystem identifier such as `loader`, `input`, or `d3d12`. |
| `stage` | string | Latest launch-stage marker, when applicable. |
| `fields` | object | Category-specific scalar values; no free-form user text. |

`fields` accepts only booleans, bounded integers, short enums, HRESULT/exception codes, sizes,
durations, counters, module base names, and project-defined identifiers. Paths are reduced to a
safe final component only when that component is diagnostically necessary. Event producers must
rate-limit hot paths and emit a counter describing suppressed repetitions.

### Categories

| Category | Examples |
|---|---|
| `crash` | exception code, safe module plus offset, last stage, exit classification |
| `api` | missing import, stub call, unsupported contract, failing HRESULT |
| `input` | device discovery, player assignment, focus, delivery path, menu/gameplay mode |
| `memory` | app limit and usage, allocation failure, pager state, compression/spill counters |
| `gpu` | adapter/device creation, device removal, DRED class, present and frame-time counters |
| `configuration` | selected title profile, knob source, parse or persistence failure |
| `compatibility` | launch outcome and evidence completeness, never an automatic compatibility claim |
| `build` | package version, source revision, build lane, enabled feature flags |

Existing `Diag("PREFIX ...")` lines remain the human-readable source of truth while structured
events are introduced. A producer should use the same stable code and field names in both forms so
logs, summaries, and issue reports can be compared.

## Export All Diagnostics

Export is an explicit controller action followed by a review/consent screen. It writes a ZIP to a
user-visible location; it never sends the ZIP. The proposed layout is:

```text
nexia-diagnostics.zip
  manifest.json
  events.jsonl
  logs/
    loader-head.txt
    loader-tail.txt
    game-log-tail.txt
  metrics/
    frame-times.csv
    memory.csv
  crash/
    summary.json
  config/
    effective-settings.json
```

`manifest.json` uses schema `nexia.diagnostics-bundle/1` and records only the Nexia package
version, source revision, console family, export schema versions, run-relative durations, included
file names, byte sizes, and SHA-256 hashes. Optional files are omitted when unavailable and listed
under `missing` with a stable reason code. `game-log-tail.txt` is opt-in on the review screen because
third-party logs are less predictable than Nexia-owned logs.

The exporter must stream to a temporary file, enforce per-entry and total-size caps, validate every
relative path, and rename into place only after the ZIP and manifest validate. A failed or cancelled
export removes its temporary file. Raw flight-recorder files, screenshots, binaries, memory dumps,
and complete game logs are excluded from the default bundle.

## Redaction and privacy boundary

Every text entry passes through the existing whitelist scrubber in `gh_crash.h` before it enters the
ZIP. Structured producers must avoid sensitive values at source; export then applies a second,
schema-aware allow-list. Unknown fields are dropped from an export even if they remain available in
a local development log.

Required rules:

1. Drop any line or field whose name or text indicates a credential, token, secret, password,
   bearer value, JWT, refresh value, QR challenge, session value, or signing material.
2. Remove strings registered through `ghcrash::AddSensitive` and reject long hex, base64, e-mail,
   network-address, host-name, and identifier-shaped values that are not explicitly allowed.
3. Reduce paths to `<path>` or a safe last component; never export parent directories.
4. Represent games by reviewed title id or executable hash only when required for grouping; never
   include a user-entered title, folder name, executable bytes, mod archive, or save content.
5. Generate the per-run correlation value locally and never persist it beyond the retained run or
   reuse it across launches.
6. Show the file classes, limits, and optional third-party log choice before export.

The export scrubber must be deterministic and idempotent. Host tests must plant each prohibited
data shape and verify it cannot appear in any ZIP entry, file name, manifest field, or error string.

## Feature flags and rollout

The names below are interface reservations, not current knobs:

| Flag | Default | Planned effect |
|---|---|---|
| `nexia.diag.structured` | off | Emit versioned structured events alongside existing text diagnostics. |
| `nexia.diag.metrics` | off | Retain bounded frame-time and memory samples. |
| `nexia.diag.export` | off | Show Export All Diagnostics after host-side tests pass. |
| `nexia.diag.game_log` | off | Allow the user to include a scrubbed third-party log tail. |

Flags must be independently switchable so event collection can be tested before ZIP creation.
Experimental code must fail closed: disabling or failing diagnostics cannot block launch, input,
rendering, saving, or clean shutdown. When implementation begins, concrete settings must follow the
repository's `gh_*` knob convention and be added to the knob reference.

## Ownership and interface boundaries

- Subsystems own event production and stable error codes.
- The diagnostics core owns envelopes, bounds, run correlation, repetition folding, and retention.
- The privacy layer owns all export allow-lists and is the only path from retained data into a ZIP.
- The launcher owns controller UI, review, cancellation, destination selection, and success/failure
  feedback.
- Compatibility records remain reviewed evidence. Diagnostics may support a finding but must never
  mark a title verified automatically.

## Acceptance criteria

Implementation is ready for combined experimental builds only when:

- host tests validate schema parsing, unknown-field tolerance, ordering, caps, repetition folding,
  cancellation, path traversal rejection, deterministic ZIP output, and cleanup after failure;
- redaction tests cover credentials, account labels, paths, e-mail addresses, IP addresses, host
  names, device identifiers, long numeric/hex/base64 strings, file names, and third-party log text;
- a synthetic run containing at least one event from every category exports into the documented
  layout and all hashes and sizes validate;
- export remains controller-operable and responsive with the maximum allowed bundle size;
- disabling every flag leaves existing Greenhouse launch and crash-report behavior unchanged;
- development and release builds are tested separately, including the release build's lack of an
  on-disk diagnostic log;
- console evidence records the loader version, active configuration line, observed result, and ZIP
  validation outcome; and
- no documentation or compatibility entry claims the feature works until those tests exist.

