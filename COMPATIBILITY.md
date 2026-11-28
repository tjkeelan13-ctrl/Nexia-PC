# Nexia PC compatibility

**Initial hardware baseline** · All three user-reported game tests are complete. **Nexia PC v0.1 Xbox Series X qualification** · Pending.

The launcher bundles Greenhouse's [compatibility dataset](corpus/compat/compat.json) with its original per-console results, package versions, dates, and limits. Those results describe the upstream builds that were tested. A result on Xbox One or Series S does not establish the result on Series X. Protected titles stay out of the smoke test and retain their existing `WONT_RUN` entries. [Upstream status definitions](docs/compatibility.md) · [Platform and title limits](docs/reference/known-limits.md)

## Hardware baseline test #001

| Field | Reported result |
|---|---|
| Title and hardware | Half-Life on Xbox Series X in Developer Mode |
| Gameplay and audio | The game ran at a reported 60 FPS with working audio. |
| Controller | Navigation relied heavily on the virtual mouse. |
| Stability | The game crashed while changing settings. The setting and steps leading to the crash were unspecified. |
| Evidence | User-reported. Independent reproduction, the FPS measurement method, and the signed MSIX version and hash are pending. |

The v0.1 build milestone still requires the smoke test below against an identified signed artifact. The report provides a starting point for the controller, crash, and performance follow-ups. [Known issues and requirements](KNOWN_ISSUES.md#hardware-baseline-test-001-follow-ups)

## Hardware baseline test #002

| Field | Reported result |
|---|---|
| Title and hardware | Garry’s Mod on Xbox Series X in Developer Mode |
| Build | Original Greenhouse. Exact version unspecified. |
| Launch and presentation | The executable launched successfully, the title screen rendered, and audio worked. |
| Workshop | Workshop addons loaded. |
| Controller and progression | Controller input was unusable. The player could not progress beyond the title screen. [NXP-GMOD-001](KNOWN_ISSUES.md#nxp-gmod-001) |
| Gameplay and FPS | Untested. |
| Evidence | User-reported. Independent reproduction is pending. |

Greenhouse’s bundled `PLAYABLE` entry comes from a separate Xbox One run on Greenhouse Launcher `0.0.901.0`. The Series X report is title-screen evidence for original Greenhouse. Qualification of the signed Nexia PC v0.1 artifact remains pending. [Greenhouse compatibility dataset](corpus/compat/compat.json)

## Hardware baseline test #003

| Field | Reported result |
|---|---|
| Title and hardware | Half-Life 2 on Xbox Series X in Developer Mode |
| Build | Original Greenhouse. Exact version unspecified. |
| Launch and gameplay | The game launched successfully and campaign gameplay worked. |
| Graphics and audio | Graphics looked good, play felt smooth, and audio worked. |
| Input and settings | Controller input and settings worked. Controller bindings could be changed. |
| Performance | The player estimated 120 FPS by feel. An FPS counter was unavailable, so the frame rate remains unmeasured. |
| Couch co-op | Unavailable during the test. |
| Evidence | User-reported. Independent reproduction is pending. |

The input, performance, and couch co-op gaps are tracked in Known Issues. [Half-Life 2 follow-ups](KNOWN_ISSUES.md#hardware-baseline-test-003-follow-ups)

## Series X smoke test

Use the exact signed artifact and certificate documented in [BUILD.md](BUILD.md). Keep the resulting test record free of account details, addresses, device identifiers, credentials, and unredacted logs.

| Check | Expected evidence | v0.1 result |
|---|---|---|
| Install in Developer Mode | Enable Device Portal on the Series X, sign in on the console, and install the MSIX using the portal's app manager. Supply the matching public certificate if the portal offers a certificate field. Record any trust or registration error. Confirm the expected version of `Greenhouse.Launcher` registers to the signed-in user. | Pending |
| Activate and navigate | Start Greenhouse Launcher. Check the library, controller navigation, themes, and in-game overlay. Close and reopen the app once. | Pending |
| x64 guest | Launch an owned, unprotected x64 title or a source-built fixture. Confirm rendered frames, input, audio where present, return to launcher, and a successful relaunch. | Pending |
| x86 guest | Repeat with an owned, unprotected 32-bit title or source-built fixture. Check graphics, input, and the guest's save or file round trip where available. | Pending |
| Upstream package and Steam path | Confirm the package list loads. Where the upstream Steam add-on is available, install it, restart when prompted and test sign-in and owned-library access on a dedicated test account. | Pending |

Record the **source commit**, **MSIX version and SHA-256**, **console model and OS build**, **test date**, **fixture or title build**, and **observed result** for each row. Associate any failure with a specific package and test condition. For the console setup, install state, and user data locations, see [deploying to a console](docs/deploying.md). For further title checks, see the [upstream smoke matrix](docs/compatibility.md).
