# Nexia PC

Nexia PC runs Windows PC games locally on Xbox Series X in Developer Mode. Browse your library with a controller, install games you own and launch them on the console.

[Signed experimental builds](https://github.com/tjkeelan13-ctrl/Nexia-PC/actions/workflows/nexia-v0.1.yml?query=branch%3Anexia%2Fv1-integration) · [Install and build guide](https://github.com/tjkeelan13-ctrl/Nexia-PC/blob/nexia/v1-integration/BUILD.md) · [Xbox compatibility](https://github.com/tjkeelan13-ctrl/Nexia-PC/blob/nexia/v1-integration/COMPATIBILITY.md) · [Roadmap](https://github.com/tjkeelan13-ctrl/Nexia-PC/blob/nexia/v1-integration/ROADMAP.md)

## Original project credits

Nexia PC is a fork of **Greenhouse**, created by **eanjohnson**. Greenhouse supplied the Windows compatibility loader, console launcher, Steam integration, graphics and input implementations, and the original compatibility research. Credit for that work belongs to the upstream author and contributors. The fork keeps their Git history and GPL-2.0-or-later licensing. [Original Greenhouse repository](https://github.com/eanjohnson/greenhouse) · [Upstream contributors](https://github.com/eanjohnson/greenhouse/graphs/contributors) · [Greenhouse website](https://playgreenhouse.app) · [Third-party notices](THIRD-PARTY-NOTICES.md)

It is an ordinary UWP app. It does not modify the console, does not need an exploit
and does not leave retail mode's protections disabled: Dev Mode is Microsoft's own
supported way to run your own apps. Inside its app container, Nexia PC maps a
game's executable into its own process and supplies the parts of Windows the
container does not provide.

## What is in it

- **A loader** for 64-bit Windows games, and a 32-bit route for older ones.
- **Graphics support**: Direct3D 11 and 12 on the console's driver, a Direct3D 9
  implementation, and a shader translator that lowers newer shaders to what the
  console accepts.
- **A launcher** driven by the controller: a library wall, themes, an in-game
  overlay.
- **An on-device Steam client** so you can sign in with your own account and
  download games you own straight to the console. It is written from scratch; no
  Steamworks SDK is used.
- **Mod support** for games that support mods, with mods fetched by the user from
  Thunderstore.
- **A signed package repository** that delivers per-game configs, themes and the
  compatibility list without a new app build.

## Status

Experimental. A small number of games are playable, more reach their menus, many do
not start. The list of what has actually been verified, per console model, is
[`corpus/compat/compat.json`](corpus/compat/compat.json); see
[docs/compatibility.md](docs/compatibility.md) for how to read it.

Honest limits:

- **Memory.** A Dev Mode app gets about 5 GB. Large modern games do not fit, and
  no setting changes that.
- **The graphics driver.** The console driver accepts an older shader model than
  current PC games target. Translation covers a lot, not everything.
- **DRM and anti-cheat.** Games wrapped in third-party DRM or protected by kernel
  anti-cheat do not run. This project does not attempt to defeat either and will
  not accept contributions that do.
- **Performance** varies from native-like to unplayable, by game.
- **Build scripts** take machine-specific values from environment variables, but
  a few helper scripts they call (the Device Portal client `wdp.py` and the Steam
  shim's `.def` generator `gen_steamdef.py`, among others) are not in the repository
  yet. [docs/building.md](docs/building.md) lists them as a known gap, to be added,
  along with every other assumption.
- Details: [docs/reference/known-limits.md](docs/reference/known-limits.md).

## Install on Xbox Series X

1. Enable Developer Mode on your Xbox Series X.
2. Open a successful experimental build on the integration branch. Download the artifact ending in `x64-experimental-test` and extract the MSIX and matching public test certificate. [GitHub Actions builds](https://github.com/tjkeelan13-ctrl/Nexia-PC/actions/workflows/nexia-v0.1.yml?query=branch%3Anexia%2Fv1-integration)
3. Install the package through Xbox Device Portal and open **Nexia PC**. The package family and signing subject still identify Greenhouse so the console can recognize an update to an existing install. [Package installation and updates](https://github.com/tjkeelan13-ctrl/Nexia-PC/blob/nexia/v1-integration/BUILD.md)

Use your own games and Steam account. The integration branch contains the current experimental source. The pinned baseline branch preserves the original build. [Experimental source](https://github.com/tjkeelan13-ctrl/Nexia-PC/tree/nexia/v1-integration) · [Pinned baseline](https://github.com/tjkeelan13-ctrl/Nexia-PC/tree/nexia/stable-baseline)

## Documentation

Start at [docs/README.md](docs/README.md). It has reading orders for building and
running, for fixing a game, and for AI coding agents.

| Topic | Document |
|---|---|
| Build | [docs/building.md](docs/building.md) |
| Deploy and debug on a console | [docs/deploying.md](docs/deploying.md) |
| How it works | [docs/architecture/overview.md](docs/architecture/overview.md) |
| Fixing a game | [docs/contributing/fixing-a-game.md](docs/contributing/fixing-a-game.md) |
| Launcher and themes | [docs/launcher/README.md](docs/launcher/README.md) |
| Steam | [docs/steam/README.md](docs/steam/README.md) |
| Packages and title configs | [docs/packages.md](docs/packages.md) |
| Mods | [docs/mods.md](docs/mods.md) |
| Compatibility list | [docs/compatibility.md](docs/compatibility.md) |
| How it was figured out | [docs/writeups/README.md](docs/writeups/README.md) |

## Contributing

The most useful contribution is making one more game work and recording the result.
Read [docs/contributing/fixing-a-game.md](docs/contributing/fixing-a-game.md).
Fixes that help a whole class of games are preferred to special cases for one.

Contributions must not include game files, proprietary binaries, Steamworks SDK
material, credentials, or anything aimed at DRM or anti-cheat.

## Legal

- Nexia PC is an independent project. It is **not affiliated with, endorsed by or
  sponsored by Microsoft, Xbox, Valve, Steam**, or any game publisher or developer.
  Product names are trademarks of their owners and are used only to describe
  compatibility.
- The repository contains **no game content and no proprietary binaries**. Runtime
  components that belong to other companies are obtained by the user from the
  vendor, or fetched on the console from the vendor's own servers; they are not
  redistributed here.
- Nexia PC **does not circumvent DRM or anti-cheat**. Games that depend on such
  protection do not run and are listed as such.
- Use it only with software you have the right to run, and in accordance with the
  agreements that apply to your console and your accounts. You are responsible for
  that.
- The software is provided as is, without warranty.

## License

Nexia PC and Greenhouse are free software, licensed under the **GNU General Public License, version 2 or (at your option)
any later version** (GPL-2.0-or-later). See [LICENSE](LICENSE).

Third-party code in the tree keeps its own licence: the QR code generator
(`corpus/vendor/qrcodegen/`) is MIT, the zstd decoder
(`corpus/downloader/vendor/zstddeclib.c`) is BSD-3-Clause (dual-licensed with
GPL-2.0), the LZMA SDK files in `corpus/downloader/vendor/` are public domain, and
`src/loader/d3d9on12ddi.h` is MIT. The optional JIT build links BoxedWine, which is
GPL-2.0-or-later and is fetched by `toolchain/build_bwjit.sh` rather than vendored;
our changes to it are `toolchain/boxedwine.patch`. Full list:
[THIRD-PARTY-NOTICES.md](THIRD-PARTY-NOTICES.md).
