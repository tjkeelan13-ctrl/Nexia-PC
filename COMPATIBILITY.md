# Nexia PC compatibility

**Nexia PC v0.1 Xbox Series X status** · Verification pending.

The launcher bundles Greenhouse's [compatibility dataset](corpus/compat/compat.json) with its original per-console results, package versions, dates, and limits. Those results describe the upstream builds that were tested. A result on Xbox One or Series S does not establish the result on Series X. Protected titles stay out of the smoke test and retain their existing `WONT_RUN` entries. [Upstream status definitions](docs/compatibility.md) · [Platform and title limits](docs/reference/known-limits.md)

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
