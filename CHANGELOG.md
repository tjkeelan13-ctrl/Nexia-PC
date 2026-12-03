# Changelog

## Experimental integration builds

- The Nexia Console theme opens on a tiled Home, Games and System dashboard. Original console illustrations, action icons and owned game artwork share one controller focus grid.
- Diagnostics and the game failure screen can send a private crash report and display the inbox receipt. A report can contain up to 16 observed loader events. A separate **Capture next launch** option records the last stage seen if a game closes the entire launcher. [Crash reporting](docs/launcher/crash-report.md)

- Owned Steam games now have one scrolling page for the artwork, playtime, primary action, description, reviews and available trailers. The controller returns from trailer playback to the same position on the page.
- The experimental launcher can restore a valid Steam session after reinstall on the same console, Windows user and package identity when protected storage is available. Confirmed sign-out clears the recovery copy. [Steam account storage](docs/steam/sign-in.md)
- The MSIX includes Nexia's Steam game bridge. Play reuses verified runtime files from the development volume, or downloads the three pinned libraries directly from Valve. Game sign-in shows its current step and accepts **B** to return to the library. A timeout preserves the saved account.
- Rebuilt the 32-bit C runtime forwarders. On the previous signed payload 232 of 234 exports failed the loader's lookup. All 234 resolve with the correction. The x64 crash observer also handles unreadable instruction bytes safely, and the launcher records terminal game outcomes before teardown. [Console reports](COMPATIBILITY.md#half-life-session-end-report)

- The launcher reacquires a controller after disconnect or a failed Windows Gaming Input read. Installed has a clean empty state and shows dimmed, selectable tiles for queued and active games.
- Steam can install two games at once, retain up to 16 active or queued requests, and continue transferring during gameplay inside Nexia. The progress screen returns to the library after verified completion. File counts exclude directory records, overlapping depots keep their selected payload, and failed installs stay resumable.
- Owned Steam title pages offer scrollable descriptions, player review summaries and trailers where Steam supplies them. The dashboard and progress screens have larger text, patterned panels and layouts checked at 720p and 1080p.
- The native x86 runner resolves nested ordinal imports and drains outstanding audio callbacks before releasing guest memory. Private crash summaries can now distinguish missing-import families and the component involved in certain x64 read faults. The reported Half-Life and Geometry Dash failures remain open. [Hardware evidence](COMPATIBILITY.md#half-life-session-end-report)

- Steam sign-in, the owned library and the optional in-game runtime share one Steam package entry. Play checks the installed runtime and its pinned files when a Steam title is selected.
- Steam transfers can continue during gameplay. The dashboard and the in-game guide share one download worker, the active account and the partial install on disk.
- Nexia PC now has its own Xbox tile and app name. Focused launcher controls and mouse hover use short animations that respect reduced motion. The GitHub landing page credits the original Greenhouse project.
- The native 32-bit runner owns its wait handle and reports distinct execution stops. The 64-bit guest gets a chance to handle access violations during startup and execution. The 0.1.2.11 Half-Life and Geometry Dash console reports remain open pending a hardware retest. [Compatibility results](COMPATIBILITY.md)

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
