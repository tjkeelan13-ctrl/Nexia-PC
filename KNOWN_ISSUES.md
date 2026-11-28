# Known issues

## v0.1 qualification

- The v0.1 Linux build and host checks passed in the implementation workspace. GitHub returned HTTP 403 when that workspace tried to publish the branch. Windows resource generation, packaging, and signing still need a successful Actions run.
- Xbox Series X install, signer trust, launcher activation, and representative x64/x86 guest behavior remain unverified. The console [smoke test](COMPATIBILITY.md#series-x-smoke-test) is the milestone gate.
- The package keeps the upstream identity and publisher. A pre-existing Greenhouse install makes test deployment an update of the same package family. An uninstall deletes app data, including local saves and sign-in state. Use a test installation and follow the upstream update guidance. [Deployment documentation](docs/deploying.md#update-do-not-uninstall)
- The package relies on upstream's signed feed for separately delivered content and the Steam add-on. Feed availability, device-side fetching from Valve, and licensed game access are separate from the MSIX build.
- The checked-in upstream launcher manifest reports `0.0.956.0`, while its compatibility dataset includes upstream observations through `0.0.1007.0`. The v0.1 staged build validates against its own manifest. The host-only checks validate the data independently of the version.
- The v0.1 candidate uses the upstream release profile. Disk diagnostics and the command channel are disabled in that profile. Use the Device Portal registration result and observable behavior as initial smoke evidence.

## Upstream dependency gaps

| Missing clean-checkout input | Baseline handling |
|---|---|
| `gen_steamdef.py` | Builds the launcher shim with the tracked export definition. The out-of-tree generator remains a dependency of the legacy build and shim workflows. |
| `wdp.py`, `ghpad_launcher.py`, `ghinput.py`, optional `wdp_relay.py` | Only required by legacy automation and diagnostic tools. CI stages and signs the package without a console. |
| `resources.pri` and handwritten stage | Linux creates a fresh stage from source and Windows generates the resource index. |
| Windows SDK/CRT, WDK headers, VC++ and DXC redistributables, MSIX build tools, upstream signing private key | The v0.1 build fetches pinned vendor inputs and generates its own short-lived test certificate. The upstream private key remains with upstream. |
| Valve DLLs, Sony PSPC runtime, game-derived shader corpus | Excluded from the distributed payload. Upstream runtime fetching and user-supplied game paths apply where supported. |
| BoxedWine, Wine, Steam add-on zlib build, `run286.py`, `_wavectl/`, `_runargs50.txt`, and the Windows trace VM | Separate upstream tests and research builds. See [the toolchain reference](docs/reference/toolchain.md) for their input requirements. |

Upstream UWP memory and API limits, driver shader-model limits, title-specific omissions, and security boundaries remain relevant. [Known limits](docs/reference/known-limits.md) · [Security model](docs/security.md)
