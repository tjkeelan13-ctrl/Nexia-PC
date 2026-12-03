# Steam sign-in

What this covers: connecting to Steam, the QR sign-in flow, and what is saved on the console afterwards.
Where the code is: `QrSignIn` and `SignIn` in `corpus/addons/steam/steam_addon.cpp`; `ghdl::CmClient` in
`corpus/downloader/cm_downloader.h`.

## Connecting to a CM server

`CmClient::connect_and_secure()`:

1. Fetches the server list from Steam's public Web API (`ISteamDirectory/GetCMList/v1/`).
2. Opens a TCP connection to the first server. Messages are length-prefixed with a `VT01` magic.
3. Completes the channel-encryption handshake. The client generates a session key, sends it
   RSA-OAEP-encrypted to Steam's public key, and from then on every message is AES-256-CBC encrypted
   with an HMAC-derived IV.

Socket receives time out after 25 seconds. Request/response calls go through `um(method, body, resp,
&eresult)`, which sends a unified service method, reads past unrelated messages (there are many right
after logon), matches the reply by job id, and gives up after 30 seconds.

Protobuf messages are encoded and decoded by a small hand-written codec in the same header; there is no
generated code and no `.proto` dependency.

## QR sign-in

On a fresh Nexia integration build, open the launcher while online. Scan the on-screen QR code with the
Steam mobile app and approve the sign-in, or press **B** to skip. An in-place app update reuses the
saved account when its sign-in is still valid. A previously installed Steam provider retains priority.

There is no password entry anywhere in Greenhouse. The user approves the sign-in in the Steam mobile app.

1. `login_anon()` logs the connection on anonymously.
2. `qr_begin("Greenhouse Xbox")` calls `Authentication.BeginAuthSessionViaQR#1`. The reply holds a
   client id, a request id, a challenge URL and a poll interval.
3. `QrMatrix` (qrcodegen) turns the challenge URL into a module matrix. The add-on passes it to the
   host's `signInScreen(title, modules, size, status, hint)`, and the launcher draws it. The add-on
   never draws anything itself.
4. `qr_poll` calls `Authentication.PollAuthSessionStatus#1` at the interval the server asked for.
5. On approval the poll reply carries the account name and a refresh token. The add-on reads the
   SteamID out of the token's `sub` claim (`JwtSubject`), saves the credential, and fetches the library.

### Rotation

Steam replaces the challenge about every 30 to 45 seconds. A poll reply may contain a new client id and
a new challenge URL; when it does, the add-on keeps the request id, adopts the new client id, and redraws
the QR code. A client that keeps showing the first code will show one that no longer works.

### Limits

- The add-on tries up to five sessions and stops after 600 seconds in total.
- The status line under the code reports progress (waiting, scanned, approved, or an offline message).

### QR codes and challenge URLs are credentials

A challenge URL is a short-lived credential: anyone who scans it and approves signs **their** phone's
account in on the console, and a photo of a live code is enough to do it. Treat screenshots, video
captures and log lines containing a challenge URL as sensitive. Do not paste them into issues.

## Sign-in is not required

`signInScreen` returns 1 when the user presses B, and the add-on stops. The account label becomes
"not signed in · skipped". The launcher still lists installed games and they still start. What is lost:

- the owned-library rows and downloads;
- a Steam session for the game. A game that checks ownership through Steam will refuse to run.

If Steam cannot be reached the label ends in "· offline" and the cached library is used.

## What is saved on the console

| File (in the app's `LocalState`) | Contents | Written by |
| --- | --- | --- |
| `gh_cred.txt` | Three lines: account name, SteamID, refresh token | `CredWrite` |
| `gh_owned_library.cache` | Offline library snapshot scoped to the saved Steam account | `FetchLibrary` |
| `gh_owned.txt` | Owned-game rows for older runtimes (see [library-and-downloads.md](library-and-downloads.md)) | `FetchLibrary` |

Facts to keep in mind:

- The token is stored as plain text. This was a deliberate trade-off so that the user is not asked to
  scan a code at every launch. Anyone with Device Portal access to the console can read the file, which
  on a console in Developer Mode means anyone who has its Device Portal credentials.
- The token is a secret equivalent to being signed in. It must never leave the device: do not log it,
  do not copy `gh_cred.txt` into a bug report, and do not write tooling that pulls it off the console.
  If you are collecting `LocalState` for diagnostics, exclude this file.
- In memory the add-on wipes token buffers with `SecureZeroMemory` (`Scrub`) once they have been used.
- Log lines from the add-on start with `ADDON steam:` and never contain the token.

## Nexia PC console-local recovery

The packaged Steam profile keeps the working sign-in in the app's private `LocalState` directory for compatibility with existing providers and the game runtime. In-place updates preserve that directory. A full uninstall removes it. After a successful provider sign-in, Nexia also asks Windows to encrypt a recovery copy with `DataProtectionProvider("LOCAL=user")`. Windows ties this protection to the local computer and the current Windows user. The app stores only the encrypted envelope on the internal development drive, outside the game library and diagnostic exports. No account details appear in the filename. [Windows app data lifetime](https://learn.microsoft.com/en-us/windows/apps/develop/data/store-and-retrieve-app-data) · [Windows data protection](https://learn.microsoft.com/en-us/windows/apps/develop/security/data-protection)

The recovery directory and files require a protected access list restricted to the owning Windows user and the exact app package. Nexia checks the owner and access list, rejects reparse points and linked files, and uses local app storage alone if secure persistence is unavailable. A device administrator controls the console and can access the existing private working credential. Keep Device Portal credentials private.

A reinstall with the same package identity and Windows user attempts recovery when its working sign-in is absent. Recovery requires the development volume, the OS protection keys and a Steam session that remains valid. A dev-storage reset, account removal or expired session can require QR sign-in. Xbox storage and reinstall behavior still need a hardware test. Confirmed sign-out under **Updates → Steam** removes the recovery envelope and the provider's working copy. If removal of a prior recovery copy cannot be confirmed, the launcher keeps Sign out available for retry.

## Later launches

The packaged launcher opens the saved local account and the matching ownership snapshot first. It then lets the player browse while a worker refreshes the library through Steam. The worker shares the metadata connection lock with Steam game sign-in and downloads. Its result applies to the account that started it. **Updates → Steam → View** starts another refresh or opens QR sign-in when the saved account needs approval.

| Result | What happens |
| --- | --- |
| Logon accepted | Label "signed in · <account>"; no QR code shown |
| Saved credential rejected as invalid, revoked or expired | The dashboard directs the player to Updates for a new QR sign-in |
| Network interruption, temporary login failure or rate limit | The bundled add-on keeps the saved account and uses the cached library |

## Signing out

`SignOut` deletes `gh_cred.txt`, `gh_owned_library.cache` and `gh_owned.txt`. The launcher only calls it after the user confirms
on the Updates page. Installed games are not touched.

## The engine's own logon

The add-on's CM connection is used for sign-in, library, downloads and Workshop. A running game is
served separately: with the engine build of the shim, Valve's client runtime makes its own connection
using the same saved credential. The loader starts it only when an installed source provides
`steam-runtime`, the `gh_engine_off` knob is not set, and `gh_cred.txt` exists. See
[in-game.md](in-game.md).

On each Play, Nexia PC verifies the runtime. Retry keeps files that match their pinned hashes and replaces damaged or interrupted copies. If the runtime folder contains unrelated items, setup leaves the folder intact and builds a clean sibling on development storage from verified files. The setup screen identifies download, integrity, storage and bridge failures separately.

On Play, the packaged engine bridge tries only the saved account. An engine timeout preserves the library sign-in. The title screen shows whether the engine is waiting for transfer metadata, connecting, signing in, or preparing game services. **B** returns to the library. Selecting Play again observes the same attempt. The queue wait expires after 25 seconds and the engine shows a recovery prompt after 90 seconds. Steam can still complete a slow login in the background. A worker inside a stalled provider retains its same-account lease until it returns. New operations report the stall and existing CDN transfers can finish. If the mapped runtime or signed-in account changed, Nexia waits for queued installs to finish and requests a fresh process to open the chosen game. A required game sign-in that fails or times out uses the same recovery. The launch marker preserves a one-time vanilla launch and limits automatic recovery to one process restart per Play. B returns to the library while waiting. If Xbox declines the restart or the fresh process still needs it, the player can retry or return. An eligible title can offer offline play after a completed sign-in failure.

A legacy engine without the saved-sign-in entry can use an existing signed-in session. If it needs to log in, the launcher asks for the updated bridge. Interactive QR sign-in belongs to the account screen.

The signed Steam-library profile omits the engine bridge’s raw developer traces and its first-chance fault dump. The launcher records fixed stage labels, elapsed time and opt-in failure counts.
