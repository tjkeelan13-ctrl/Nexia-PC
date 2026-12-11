# Library, art and downloads

What this covers: listing the games an account owns, cover art, play time, downloading and verifying a
game from Steam's CDN, and Workshop items. Where the code is: `corpus/downloader/cm_downloader.h` and
`cm_workshop.h` (`namespace ghdl`), `corpus/addons/steam/steam_addon.cpp`, `src/loader/gh_art.h`.

Library refreshes and downloads use the signed-in Steam session. [Steam sign-in](sign-in.md)

## Adding a game from the Steam Store

Open the product from the dashboard’s Store. The Xbox browser action hands the official Steam product URL to the system’s HTTPS handler. Complete checkout or claim an available license directly with Steam using the account you use in Nexia. The browser may ask for its own sign-in. The public product QR opens the same game on another device, including when Xbox cannot launch a browser. Checkout availability on Series X Developer Mode still needs a hardware test. [Windows URI launch behavior](https://learn.microsoft.com/en-us/windows/apps/develop/launch/launch-default-app)

After returning, choose **Check ownership**. Nexia refreshes its signed-in Steam library and matches the exact app ID. If Steam has yet to return the game, you can check again. A title reported by that account opens through its ordinary library entry. Steam handles final prices, payment and receipts. Game compatibility is tracked separately. [Compatibility results](../../COMPATIBILITY.md)

## Owned library

`FetchLibrary` calls `ghdl::ListOwnedGames`, which logs on with the saved token and calls
`Player.GetOwnedGames#1` (`list_owned_games`) asking for app info and free
subscriptions. Past free play alone does not qualify a game for the bundled provider’s query. Each game comes back with app id, name, play time and last-played time.

The bundled provider keeps an account-scoped snapshot in `LocalState\gh_owned_library.cache`. The first line identifies the cache version and account locally. The remaining lines use five tab-separated fields. A copy of the rows goes to `LocalState\gh_owned.txt` for existing game runtimes:

```
appid <TAB> name <TAB> playtime_forever <TAB> playtime_2weeks <TAB> rtime_last_played
```

The packaged launcher opens a matching saved library immediately and refreshes it in the background while the player browses. An empty or mismatched cache yields no ownership rows until Steam replies. The same account-scoped rows are projected for older game runtimes before Play. Updates → Steam → View refreshes the library on demand. An older unscoped list requires one online refresh before the bundled provider can display it. A successful empty Steam reply clears the list. Signing out clears the snapshot.

| `ListOwnedGames` result | Meaning |
| --- | --- |
| `0` | List fetched |
| `-1` | Could not connect |
| `-2` | Saved sign-in refused. **Updates → Steam → View** opens QR sign-in. |
| `-3`, `-10` | Request failed or reply could not be read |

`Enumerate` turns the list into `GH_ROW_ACQUIRE` rows with the sub-label "owned".

Adding a title configuration provides launch settings for that game. The launcher offers a Steam download only after the account library reports the app ID. Local games and resumable downloads also appear in their own right. An unavailable cover never hides an owned title.

### Play time

Play time and last-played arrive in the same reply and are passed to the launcher in the row
(`playForever`, `play2Weeks`, `lastPlayed`). There is no separate request for them. How the launcher
shows and sorts by them is in [../launcher/library.md](../launcher/library.md).

## Cover art

The Xbox requests public artwork from Steam by app ID for the current account’s library and verified local Steam installations. It first requests a standard cover or banner from Steam's CDN. For hashed asset paths, it asks Steam's public store service for the filename. These requests only need the game ID.

Covers and wide backgrounds are saved automatically across the whole library. Disk reads and decoding run independently of the network, so a saved game can appear while another page downloads. A confirmed missing image is checked again after 14 days. [Offline game pages and storage](../launcher/library.md#art-gh_arth)

## Downloading a game

`Acquire` in the add-on calls `ghdl::DownloadApp`. One CM connection handles metadata for the whole download.

### Direct downloads in Nexia

Choose a game in the Steam library and select **Install**. New integration installs start with **Fast downloads** enabled. The launcher remembers an explicit choice. Use **Menu → Packages → LB** to change it before the next install. An older compatible Greenhouse Steam provider can use the packaged downloader with the same signed-in account while keeping its own library, sign-in, Workshop and in-game runtime.

The downloader can keep up to four content requests active and reuse each connection across files. It also groups new single-chunk files so a game with many small assets can use those requests. The install thread validates decoded chunks and writes them in order. With the packaged downloader, **B** returns to the library and keeps the install running. Open its title and select **Download progress** to see it again. **X** stops it and preserves completed data for Resume. You can start the transfer and play a different installed game while it downloads. Verifications and providers with the original synchronous interface keep their **B** cancel action. An outstanding network operation may take time to finish. A resumed transfer checks existing data before counting it as complete.

The game page measures progress against the uncompressed files in the final Steam manifests. Bytes count once a chunk has been checked and written or existing content has passed verification. All depots share the same total. File counts include completed files. The bar can pause during a large hash check, a stalled connection, or a retry. It reaches 100% after installation or verification succeeds. Older providers can still report whole percentages.

The progress screen shows recent speeds for three parts of an install, resume or verification. **Download** shows game data received from Steam in Mbps, including retried chunk bodies. **Disk read** shows existing game data read for verification or repair in MB/s, including reads served by the file cache. **Disk write** shows validated game data newly written in MB/s. A fresh install can show zero reads. A successful verification can show reads with zero downloads or writes.

Rates use decimal units and a rolling window of about two seconds. The screen shows “measuring” while it collects the first samples and “unavailable” for a measurement the active provider cannot supply. The downloaded total and elapsed time cover the whole operation. For Series X comparisons, record the game, branch, storage device and elapsed time alongside the rates.

### Background transfers

The packaged Steam provider runs up to two game installs or resumes concurrently while Nexia is active. Additional requests wait in order, up to 16 running and queued games combined. On a waiting game’s transfer page or in the in-game Downloads guide, press **Y** for **Download this next**. The row shows **Up next** and starts when a running transfer frees a slot. Nexia saves the order for pending transfers on the same account across restarts. Each game has its own progress, destination and stop action. Open the game from Installed to inspect its transfer. Press **X** to stop only that game. The downloading game stays locked against play, verify and uninstall until its worker has finished.

Steam metadata sign-ins take turns while obtaining the manifests and keys. Starting an installed Steam game can briefly wait for that step. Each download closes its metadata session before independent CDN reads and disk writes continue. Space checks allow for data the other job still needs to write to the same drive.

If the launcher restarts, it checks each pending request against the signed-in account and its owned library. An explicit stop removes that game's recovery request. Sign-out clears them all. Xbox can suspend Nexia when another Xbox application takes over. The Windows loopback fixture exercises two simultaneous installs with different data at identical relative filenames, and checks their separate completion markers. Live Steam service behavior, network and storage contention and Xbox suspension still require Series X testing.

### Steps

1. **App info.** `pics_access_token` then `pics_product_info` fetch the app's product info (PICS). The
   reply is either inline or a pointer to a gzip'd text file that is fetched over HTTP. The text VDF is
   parsed by `parse_app_depots_vdf`.
2. **Depot selection.** `get_app_depots` keeps depots for the chosen branch and skips depots marked for
   other operating systems, non-English language depots and low-violence variants. A depot that points
   at another app (`depotfromapp`) is resolved under the owning app. Depot ids listed in the title
   config's `steamSkipDepots` are left out. The branch comes from the title config's `steamBranch`
   (default `public`).
3. **Keys and manifests, per depot.** `get_depot_key` asks Steam for the depot's decryption key. A depot
   that Steam explicitly denies access to is skipped. A failed key request or unreadable manifest for a selected depot stops the install and can be retried. `get_manifest_code` calls
   `ContentServerDirectory.GetManifestRequestCode#1`; `get_content_servers` calls
   `ContentServerDirectory.GetServersForSteamPipe#1`. The manifest is then a plain GET:
   `/depot/<depot>/manifest/<gid>/5/<code>`. It arrives zipped; `parse_manifest` reads the file list,
   decrypting file names with the depot key when they are encrypted.
4. **Merge.** `merge_file_entries` resolves duplicate entries within each depot. Overlapping depots write a destination once using the later payload and its original key. An empty placeholder cannot overwrite a real payload. Directory records are created on disk. The file count includes regular files, including zero-byte files. Directory and unsupported link records do not contribute to the total.
5. **Space check.** See "Disk space" below.
6. **Files.** Files are written in priority order (`file_write_prio`): what the game needs to start
   comes first. Each file is a list of chunks; each chunk is `GET /depot/<depot>/chunk/<sha1 hex>`.
7. **Marker.** `write_install_marker` writes `gh_install.txt` (`app=<id>` and `complete=0|1`) in the
   install folder. The marker switches to complete only after all required files and chunks have been processed without errors. Only then does progress reach 100% and the foreground download screen return to the library. An interrupted write, verification failure or failed marker replacement leaves the install resumable. The launcher log records the terminal phase, app ID and completed/expected file counts. With local diagnostics enabled, **Export All Diagnostics** includes failure counts for metadata, incomplete files, storage, marker writes and other provider errors.

### Decoding a chunk

`decode_chunk`:

1. AES-256 decrypt with the 32-byte depot key. The first 16 bytes are the IV, itself ECB-encrypted; the
   rest is CBC with PKCS7 padding.
2. Decompress according to the magic at the start of the plaintext:

| Magic | Format | Decoder |
| --- | --- | --- |
| `VSZa` | zstd | `corpus/downloader/vendor/zstddeclib.c` |
| `VZ` | LZMA | `corpus/downloader/vendor/LzmaDec.c` |
| `PK\x03\x04` | zip / deflate | zlib inflate |
| none | stored | — |

3. Both download modes require the decoded size and SHA-1 to match the manifest.
   A chunk that does not match is discarded and counted as a failure; it is never written.

All decoding happens in-process on the console. `toolchain/steam_chunk_decode.py` is a small host-side
reference decoder for one chunk file, useful when debugging a format change:
`steam_chunk_decode.py <chunk.bin> <depot_key_hex> [expected_sha1]`.

### Resume, verify, repair

`write_or_repair_file` handles all three:

- **Resume.** Both download modes check existing files against the manifest, even when their lengths match. Valid chunks stay on disk and only missing or damaged chunks are fetched.
- **Verify** (`GH_ACQ_VERIFY`). Each file is hashed whole against the manifest's content hash. A file
  that differs is repaired in place, chunk by chunk.
- **Cancel.** The install thread polls the controller while waiting for content requests. Workers stop starting new requests on cancellation. An interrupted download keeps its incomplete marker for Resume.

HTTP requests retry: two tries per host, eight in total across content servers (`http_fetch_retry`).

### Where files land

`installDir(app)` returns the existing folder for that app id if there is one, otherwise a new
`D:\DevelopmentFiles\gh_games\app_<id>\`. The launcher recognises an install again by its
`steam_appid.txt` and `gh_install.txt`.

### Disk space

- After reading the manifests, the installer measures how many bytes this game still needs, allows for the remaining writes of other active installs on the same drive, and keeps 2 GiB free. If the payload will not fit, the game page shows an amount such as **Free 2.4 GB to resume**. The display rounds up to the next tenth of a decimal unit.
- If the drive fills during a write, Nexia checks space again after the files close. When a quota or an older provider cannot supply a measured shortfall, the page asks you to free space on the games drive. **Resume install** checks the drive again and reuses existing files.

### Progress and results

Progress phases reported to the host: connecting, signing in, finding files, downloading (or checking
files / repairing), storage full, done, and `error-*`.

| `DownloadApp` result | Meaning |
| --- | --- |
| `0` | Complete |
| `> 0` | That many chunks failed; the tree is marked incomplete |
| `-1` / `-2` | Connect / logon failed |
| `-3` | No app info |
| `-4` | No content servers |
| `-8` | No depots this account can download |
| `-9` | Not enough disk space |

Log lines start with `GHDL` and are rate-limited (`g_logBudget`).

### Transport note

Parallel chunk requests use HTTPS with Windows certificate validation and verify decoded size and SHA-1 against the manifest. Ordinary requests share a 16 MiB buffer reservation budget. Unusually large chunks run one at a time with a 64 MiB limit per decoded chunk or response body. These bounds apply to memory, independent of bytes per second. Metadata and the legacy downloader retain the upstream certificate policy in `http_fetch`.

## Workshop

Code: `corpus/downloader/cm_workshop.h`, and `WorkshopSync` / `WorkshopQuery` / `WorkshopSubscribe` in
the add-on. A title opts in with `"workshop": true` in its title config.

- A Workshop item for a SteamPipe game is a manifest in the app's own workshop depot, so it downloads
  through the same manifest and chunk code as a game.
- Everything goes through `PublishedFile.*` service methods on the user's own session: `GetUserFiles`
  (subscriptions), `GetDetails`, `QueryFiles` (browse and search), `Subscribe`, `Unsubscribe`.
- Items land in `<DevelopmentFiles>\gh_games\workshop\content\<app>\<item id>\`.
- Sync state is written to `LocalState\gh_workshop_<app>.txt`, one item per line:
  `id, manifest, size, time_updated, folder, title` (tab separated).
- Sync keeps a reserve free on the drive (default 4096 MB, minimum 512; override with
  `LocalState\gh_ws_reserve_mb.txt`). An item that does not fit is skipped, not half-written.
- In the launcher, starting a Workshop title syncs subscriptions first, and the Workshop browser lists
  Subscribed, Popular, Trending, Newest and Search. See [../launcher/library.md](../launcher/library.md).

Open Workshop from the game page. LB and RB switch tabs while results load. A opens an item, left and right browse available pictures, and up and down scroll the description. X on the item page enables or disables it for this game on this console. **Menu → Disable all Workshop items on launch** starts a clean Workshop test and keeps the account subscriptions and cached downloads. Resume the Workshop to restore the previous individual choices.

On a results list, X marks an item. Menu offers **Subscribe selected**, **Unsubscribe selected**, **Subscribe all shown** and **Unsubscribe all for this game**. “Shown” includes the pages already loaded in the current tab. Unsubscribe all snapshots the signed-in account’s subscriptions for this Steam app, including further pages. The confirmation shows the count. Leaving during a batch stops remaining requests after the current one. Successful changes affect the Steam account across devices. A failed or inconsistent snapshot leaves the batch untouched. The packaged provider supports snapshots of up to 5,000 items.

An item page uses its Workshop thumbnail and up to eight additional image previews from supported Steam image hosts. Publishers determine which pictures and descriptions are available. Live account changes, GMod mounting and any effect on console loading times still require hardware testing. See [in-game.md](in-game.md).

## Side-loading without Steam

`toolchain/deliver_game.py` pushes a game tree you already have from a PC to the console through Device
Portal. It is a development tool, is unrelated to the Steam add-on, and currently imports a helper
module that is not in the repository. See [../deploying.md](../deploying.md).
