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

## After v0.1

Xbox Series X qualification gates all major architecture work. Before implementation, make an explicit roadmap update for each later milestone and define its acceptance criteria. Keep the build and console smoke checks available for regression testing.
