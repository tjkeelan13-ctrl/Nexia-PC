# Changelog

## Experimental integration builds

- Nexia Console opens on a controller home screen with an eligible last-played game, owned library, packages, themes and diagnostics. The launcher respects a saved theme choice.
- The library now lists owned Steam titles, actual installs and resumable transfers. Compatibility profiles no longer create game tiles. The bundled Steam provider keeps its cached library separate for each signed-in account.
- Bounded Steam downloads read directly into the destination buffer when the server supplies a usable length. Four test chunks required 72 WinHTTP reads, down from 264 for the same payload, with identical verified files.
- Session results distinguish nonzero exits, launch failures, runtime failures, crashes and missing exit evidence. Players can enable private three-day crash summaries in Diagnostics. [Crash sharing](services/crash-intake/README.md)

- The Steam progress screen now shows live download, disk read and disk write speeds during install, resume and verification.

- Steam game installs now fetch up to four chunks concurrently, including batches of small files. The download screen reports network and disk-write rates separately. Fast downloads defaults on in the Steam library profile and respects a saved off setting.

- Included Greenhouse's Steam library add-on in the signed launcher. Fresh installs can open QR sign-in at startup. In-place updates keep the saved account, and an installed Steam provider takes precedence. Games that require the separate in-game runtime can get it through Packages.

## v0.1 · In progress

- Established the Nexia PC vision, shared roadmap, architecture audit, build instructions, and Series X verification record.
- Based the milestone on Greenhouse `ecc0acaf615bf69960cc2adf3fa815bd13f294e6` with its history, license, notices, package identity, and upstream link retained.
- Added pinned dependency setup, fresh launcher staging, host tests, package inventory and architecture checks, and a GitHub Actions workflow for signing and downloading Xbox test MSIX artifacts.
- Retained the existing runtime and add-on interfaces. Xbox Series X qualification remains open.
