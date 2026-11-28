# Nexia PC architecture

v0.1 starts from Greenhouse commit [`ecc0acaf615bf69960cc2adf3fa815bd13f294e6`](https://github.com/eanjohnson/greenhouse/commit/ecc0acaf615bf69960cc2adf3fa815bd13f294e6). The fork and upstream pointed to that commit at the start of the audit. The baseline inventory covers 419 tracked files across the launcher and loader, source fixtures and data, host tests, packaging tools, historical probes, graphics investigations, and documentation. The checkout has no submodules or pre-existing GitHub Actions workflows.

| Area | Role in the baseline |
|---|---|
| `src/host/Assets/`, `src/host/AppxManifest.launcher.xml` | Tile assets and x64 `Windows.Xbox` UWP manifest. The manifest activates `p0_spike_host.exe` via the existing `Greenhouse.Launcher.App` entry point. |
| `src/loader/guest_loader.cpp`, `gh_*.h`, `launcher_ui.h` | CoreApplication and launcher on the UI thread. A worker maps the guest PE, binds imports using the system or upstream Win32 shims, and executes guest code within the same UWP process. |
| `src/loader/x86/`, `corpus/x86sys/` | x86 guests use the upstream PE32, interpreter and native paths, with the built-in guest CRT and forwarders. The optional BoxedWine JIT is a separate research build. |
| `src/loader/gh_d3d9*.h`, `gh_audio.h`, `gh_input.h`, shader tools | Graphics use the console driver, with D3D9-on-12 and shader backporting where needed. Audio, input, and overlay remain upstream. |
| `corpus/titles/`, `corpus/compat/`, `corpus/themes/`, `corpus/web/` | Package data for title config, upstream compatibility evidence, UI, and optional LAN management. Users supply games through supported sources. |
| `corpus/addons/`, `corpus/downloader/`, `gh_repo.h` | The launcher validates signed package metadata and loads add-ons. Steam services come from the separate Steam add-on. Valve runtime files are fetched on-device from Valve via upstream's pinned runtime flow. |
| `toolchain/`, `toolchain/nexia/`, `tests/x86/` | Historical builds, deployment and component tools, the v0.1 Linux-to-Windows CI path, and automated host checks. |
| `src/spikes/`, `src/p0_spike/`, older host manifests, `pc/import_auditor/` | Historical or research entry points outside the launcher artifact. |

The release-mode baseline retains the upstream package family `Greenhouse.Launcher_mgw46vk3ppz9w`, release repository trust key and default service URL. Package signing authenticates the MSIX independently of the key that authenticates repository updates. Games and add-ons share the app's process and its data access. The remote relay is compiled out by default.

For the launch lifecycle and subsystem contracts, use the upstream documentation. [Architecture overview](docs/architecture/overview.md) · [Security model](docs/security.md) · [Packages](docs/packages.md) · [Add-on ABI](docs/addons.md)

The concurrent workstreams use shared input, presentation, diagnostics, and pager contracts. [Development coordination](docs/nexia-development.md#shared-contracts)
