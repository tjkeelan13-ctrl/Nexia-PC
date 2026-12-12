# Build Nexia PC v0.1

## Public downloads

Download the signed `Nexia-PC-<version>-x64-test.msix` from the project's public GitHub Releases page. Each integration release includes the matching certificate, SHA-256 checksum, corresponding source and the changes since the preceding version. The download link works without a GitHub account. [Nexia PC Releases](https://github.com/tjkeelan13-ctrl/Nexia-PC/releases)


Install the current experimental MSIX directly through Xbox Device Portal. The OpenGL renderer includes its Visual C++ runtime. Leave the dependency list empty. The older 0.1.2.102 package used a separate VCLibs framework. An existing framework can stay installed. On first Play, Nexia retrieves Valve's runtime directly from Valve if the required files are missing.

The baseline uses the upstream x64 UWP launcher package, with both guest architectures enabled. Linux compiles and stages it. Windows generates the PRI, packs the MSIX and signs it. This is a repeatable build from a named source revision and pinned vendor inputs. Hosted runner updates and fresh signing certificates can change the resulting bytes between runs.

## Download a GitHub Actions build

1. Open **Actions → Nexia PC v0.1**. Pushes and pull requests run host tests. Baseline and integration branch pushes also stage and sign after their tests pass. Once the workflow is on the default branch, **Run workflow** accepts a four-part version. The baseline default is `0.1.0.0`. Integration defaults to `0.1.2.<run number>` so successive candidates have distinct versions. When supplying a version or packaging locally, use a new version for each distinct candidate. Diagnostic history is scoped by package version.
2. Open a successful run and download `Nexia-PC-<version>-x64-baseline-test` or `Nexia-PC-<version>-x64-experimental-test` under **Artifacts**. It contains the MSIX, its public `.cer`, `SHA256SUMS.txt`, the full corresponding source archive, and the source commit. It also includes the Linux tool versions and a SHA-256 inventory of the staged payload. GitHub keeps the final artifact for 14 days.
3. Check the downloaded MSIX against `SHA256SUMS.txt`. Keep the matching certificate from that same run. Follow [Series X verification](COMPATIBILITY.md#series-x-smoke-test).

The experimental package appears as **Nexia PC** in the Xbox app list. Its tile, phone management page and launcher use the Nexia PC name across themes.

If Xbox Device Portal shows **UWP** in a locked deployment field, leave it as shown and install the MSIX as an in-place update in Developer Mode. Microsoft's package installation API for Xbox requires the package filename and has no required drive parameter. Nexia stores downloaded games on the development volume independently of that field. Device Portal may show the existing package identity `Greenhouse.Launcher`; keeping that identity allows an update to retain the app's private local data. [Device Portal installation API](https://learn.microsoft.com/en-us/windows/uwp/debug-test-perf/device-portal-api-core#install-an-app) · [Deployment and storage](docs/deploying.md#update-do-not-uninstall)

Start the updated launcher once while your Steam session is valid to enroll it for local reinstall recovery. The experimental build uses Windows user-bound encryption and a package-restricted directory on the console's development storage. If the console cannot provide both, the existing private app-local sign-in still works for in-place updates. A full uninstall, storage reset or expired Steam session can then require QR sign-in. [Steam sign-in and recovery](docs/steam/sign-in.md)

Each run signs with a fresh 90-day certificate whose subject matches the inherited manifest publisher, `CN=Greenhouse`. The private key stays in the runner's current-user certificate store until cleanup. The certificate is for local Developer Mode testing. The inherited package identity means the test package can target an existing Greenhouse installation. Use a test console or back up its app data and confirm your deployment plan before updating. The build version must be higher than the installed version for an in-place update. Certificate trust and update behavior on Xbox still need verification.

To configure the upstream fetch remote in a new clone, run `git remote add upstream https://github.com/eanjohnson/greenhouse.git` followed by `git fetch upstream`.

## Reproduce the build from a checkout

Use a fresh x86-64 Linux checkout with Bash, Python 3.11+, curl, tar, GCC/G++, and LLVM 19 (`clang-cl`, `lld-link`, `llvm-dlltool` on `PATH`). The runner installs LLVM 19 from Ubuntu 24.04 and records the compiler version.

```sh
toolchain/nexia/test-host.sh
toolchain/nexia/fetch-inputs.sh --accept-microsoft-license
mkdir -p artifacts
python3 toolchain/nexia/stage-verified.py 0.1.0.0 artifacts/nexia-0.1.0.0 --repeat
```

The staging command takes a new output directory and writes the manifest version inside it. It produces the unsigned payload and a separate linker map. It uses the tracked `steam_api64.def` to build the inherited offline shim, includes the title and theme data and package notices, and uses Greenhouse release settings. The inherited development deployment commands are documented upstream. [Upstream build guide](docs/building.md)

The baseline linker uses `/Brepro` for both the x64 and x86 stage binaries. The hosted baseline workflow requires two independent stages to match before passing the first stage to the Windows job. `stage-verified.py` writes the checksum inventory and build tool versions beside the payload. The Windows job verifies that inventory after transfer, then verifies the signed package separately.

On Windows with PowerShell 7.4+ and Python 3.11+, use a checkout of the same source revision with `core.autocrlf=false`, and transfer the `stage` directory byte for byte. Run:

```powershell
./toolchain/nexia/pack-test-msix.ps1 -Stage C:/build/stage -Output C:/build/artifact -Version 0.1.0.0
```

The script fetches Microsoft BuildTools, creates `resources.pri` from the staged files and manifest, runs MakeAppx and SignTool, verifies the signature, then unpacks the package and compares its content to the validated stage. On a local Windows build, Windows may ask you to confirm temporary trust in the public test certificate. CI uses the disposable hosted runner's machine root store so verification can run unattended. The script removes the temporary trust entry by thumbprint during cleanup.

## Experimental software OpenGL

The Steam profile builds the Nexia WGL provider and Mesa 24.3.4 softpipe from source for x64 AppContainer. Both link the static Visual C++ runtime. The baseline retains its existing OpenGL stub. The Linux build requires LLVM 19 including llvm-lib and llvm-readobj, Flex, Bison, M4, and CPython 3.11–3.13 with pip on x86-64. The build installs hash-pinned wheels in temporary storage. It verifies the [Mesa source archive](https://archive.mesa3d.org/mesa-24.3.4.tar.xz) before extraction. See [the build script](toolchain/nexia/mesa_payload.py) and [source patches](toolchain/nexia/mesa).

The Linux build checks the imports of both graphics libraries. Windows runs real context creation, swaps, session isolation and D3D upload tests using only the packaged graphics DLLs. Package checks reject any declared framework dependency. Hardware validation on a console without a previously installed framework remains separate.

## Experimental Steam add-on

The `nexia/v1-integration` workflow stages the `steam-library` profile. Its signed MSIX includes the project's x64 Steam library provider at `addons/steam/addon.dll` and its source-built game bridge at `addons/steam/steam_api64.dll`. A fresh install can open Steam's QR sign-in from the launcher. Packages shows one **Steam** row. On first Play, the console can fetch the three pinned Valve libraries and reuse them across builds. The runtime is verified at Play, and a previously installed verified account provider retains sign-in precedence. The v0.1 staging workflow uses the `baseline` profile. To reproduce the experimental stage locally, add `--profile steam-library` to the Linux staging command above and `-ProfileName steam-library` to the Windows packaging command.

The workflow also publishes the bundled DLL, its checksum, corresponding sources and notices in `Nexia-PC-Steam-addon-<version>-publisher`. The bundled downloader supports concurrent requests by default in this profile. The launcher can use it for game transfers from older compatible Steam providers when both providers have the same saved account. The packaged bridge also supports verified runtime files from older Steam package installations. [Steam package publication](docs/steam/runtime-fetch.md#the-published-package-one-package-called-steam)

## Dependency provenance

| Input | Version and source |
|---|---|
| xwin and Visual Studio package manifest | xwin 0.10.0 with the pinned [Microsoft channel entry](toolchain/nexia/vs-channel.json) for VS 17.14.37906.3. xwin fetches Windows SDK 10.0.26100 and matching VC143 compile-time headers and libraries, including C++/WinRT. |
| WDK headers | Microsoft.Windows.WDK.x64 10.0.26100.6584. Only `d3d10umddi.h` and `d3dumddi.h` are extracted. |
| Guest VC++ redistributable | Microsoft VC143 x64 redist VSIX 14.44.35211, with the 14.44.35112 archive directory. The package uses the same set for normal guests, UE4SS runtime fallback, and DXC's runtime imports. |
| DirectX Shader Compiler | Microsoft DXC v1.9.2607 x64. Stages `dxcompiler.dll` and the supplied distribution notices. |
| PRI, pack and signing tools | Microsoft.Windows.SDK.BuildTools 10.0.26100.6584 x64 tools from NuGet. |

The documented fetch flag accepts the Microsoft SDK terms used by xwin. The fetch scripts check vendor archive SHA-256 values and put licensed build inputs and generated binaries in ignored paths. Use the official Microsoft packages under their terms. See [third-party notices](THIRD-PARTY-NOTICES.md) for redistribution and [known issues](KNOWN_ISSUES.md) for the legacy build gaps.

The experimental signing pipeline fetches the pinned zlib 1.3.1 source from the upstream GitHub release, with the upstream fossil archive as a fallback. Each candidate must match the pinned SHA-256 before extraction. The pipeline rebuilds the bundled Steam provider in a differently named checkout, tests recovery from a corrupt source using the verified archive, and compares both DLLs byte for byte before signing.
