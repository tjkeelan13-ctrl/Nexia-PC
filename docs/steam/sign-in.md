# Steam sign-in

What this covers: connecting to Steam, the QR sign-in flow, and what is saved on the console afterwards.
Where the code is: `QrSignIn` and `SignIn` in `corpus/addons/steam/steam_addon.cpp`; `ghdl::CmClient` in
`corpus/downloader/cm_downloader.h`.

## Connecting to a CM server

The launcher uses the bundled Steam library client for sign-in, including when an older
Steam runtime package is installed. `CmClient::connect_and_secure()` reads the public Steam
server directory over verified HTTPS. It tries `GetCMListForConnect/v1` first and
`GetCMList/v1` if the first list is unavailable. If neither list is usable, it tries the
[public Steam bootstrap servers used by SteamKit](https://github.com/SteamRE/SteamKit/blob/master/SteamKit2/SteamKit2/Steam/Discovery/SmartCMServerList.cs).

QR sign-in first tries a secure WebSocket on port 443 and can switch to the encrypted TCP
connection. Later attempts rotate servers and which transport goes first. The WebSocket
uses WinHTTP certificate checks, accepts only Steam hosts, and refuses redirects. TCP
uses Steam's channel-encryption handshake. Both send ClientHello before requesting a
session. The library and downloads prefer TCP and can use the secure WebSocket if the
TCP connection fails.

Protobuf messages are encoded and decoded by a small hand-written codec in the same header; there is no
generated code and no `.proto` dependency.

## QR sign-in

After installing or reinstalling Nexia PC, scan the code with Steam Mobile and approve
the sign-in. **B** skips sign-in. If the console recovered an existing account, the
screen offers **B** to use that account instead. An in-place update keeps the working
sign-in.

To request another code, open **System → Updates**, highlight **Steam** and press
**Menu (☰)**. Select **Sign in to Steam with QR code** or **Show new Steam QR code**.
The option is available when downloads and game sign-in have finished. **Refresh Steam
library** keeps the current account. You can cancel a replacement without signing out.

There is no password entry anywhere in Greenhouse. The user approves the sign-in in the Steam mobile app.

1. The secure WebSocket uses Steam’s pre-login authentication service. On TCP, `login_anon()` opens an anonymous session first.
2. `qr_begin` calls `Authentication.BeginAuthSessionViaQR#1`. The reply holds a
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
- The screen identifies whether the server list, connection, session, QR request or polling failed. Steam rate limits stop automatic retries. A connection failure does not count as a deliberate skip.

### QR codes and challenge URLs are credentials

A challenge URL is a short-lived credential: anyone who scans it and approves signs **their** phone's
account in on the console, and a photo of a live code is enough to do it. Treat screenshots, video
captures and log lines containing a challenge URL as sensitive. Do not paste them into issues.

## Sign-in is not required

`signInScreen` returns 1 when the user presses B, and the add-on stops. The account label becomes
"not signed in · skipped". The launcher still lists installed games and they still start. What is lost:

- the owned-library rows and downloads;
- a Steam session for the game. A game that checks ownership through Steam will refuse to run.

When a saved account is available, a temporary network interruption keeps its matching cached library. A fresh sign-in needs a response from Steam before the launcher can draw a code.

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
| Saved credential rejected as invalid, revoked or expired | Nexia signs out the rejected session and offers a fresh QR code at the next safe launcher screen. B leaves Steam signed out. |
| Network interruption, temporary login failure or rate limit | The bundled add-on keeps the saved account and uses the cached library |

The launcher checks the saved session online at startup and periodically while the dashboard is active. An in-game account-confirmation timeout requests a separate check. Only a Steam logon reply rejecting the current saved credential triggers automatic sign-out. A changed password can invalidate a session. Steam does not send Nexia a password-change notification, and the Xbox needs connectivity to learn that the session was revoked.

After rejection, Nexia excludes that credential from reinstall recovery, stops its Steam requests and waits for active operations to settle before opening QR sign-in. Approve the fresh code in Steam Mobile. To defer, press **B** and return later through **System → Updates → Steam**. Installed games, save files and public travel-page files stay on the console. The account library is populated again from the approved session.

## Signing out

`SignOut` deletes `gh_cred.txt`, `gh_owned_library.cache` and `gh_owned.txt`. Use it to sign out manually after confirmation on the Updates page. Installed games are not touched.

## The engine's own logon

The add-on's CM connection is used for sign-in, library, downloads and Workshop. A running game is
served separately: with the engine build of the shim, Valve's client runtime makes its own connection
using the same saved credential. The loader starts it only when an installed source provides
`steam-runtime`, the `gh_engine_off` knob is not set, and `gh_cred.txt` exists. See
[in-game.md](in-game.md).

On each Play, Nexia PC verifies the runtime. Retry keeps files that match their pinned hashes and replaces damaged or interrupted copies. If the runtime folder contains unrelated items, setup leaves the folder intact and builds a clean sibling on development storage from verified files. The setup screen identifies download, integrity, storage and bridge failures separately.

On Play, the packaged bridge uses the saved account. The launcher shows which step Steam has reached and lets the player press **B** to return to the library. The metadata queue waits up to 25 seconds. The native login has a 100-second overall deadline, with shorter limits for individual connection, account-confirmation and service steps. Reopening Play observes the same worker, including a late success. On timeout the launcher shows the unfinished step. **A** retries. An unreadable local account can be reread in place. A blocked native runtime requires a fresh process, and Nexia waits for active installs before an explicitly requested restart. An install still waiting to begin can reuse its account-scoped request after Steam recovers. **X** offers offline play only for eligible games after the login worker has finished safely. The timeout alone preserves the saved sign-in.

A legacy engine without the saved-sign-in entry can use an existing signed-in session. If it needs to log in, the launcher asks for the updated bridge. Interactive QR sign-in belongs to the account screen.

The signed Steam-library profile omits the engine bridge’s raw developer traces and its first-chance fault dump. The launcher records fixed stage labels, elapsed time and opt-in failure counts.
