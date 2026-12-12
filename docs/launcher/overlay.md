# The in-game overlay and on-screen QR codes

What this covers: the panel you can open over a running game (remap, input settings, invites, return to the launcher), how it is composed onto the game's frame, its limits, and how QR codes are drawn and handled.
Where the code is: the `Overlay*` functions in `src/loader/launcher_ui.h`, `OverlayPollChord` and the present path in `src/loader/guest_loader.cpp`, `GhUiQr` in `src/loader/gh_ui.h`, `corpus/vendor/qrcodegen/`.

Note on names: `src/loader/gh_ovl.h` is not this overlay. It is a file overlay that lets a mod profile shadow files in a game folder; see [../mods.md](../mods.md).

## Install a game while playing

In the experimental Steam build, press **Menu + View**, highlight **Downloads** and press **A**. **X** opens Downloads directly.
Select another owned title and press **A** to install or resume it. **B** returns
to the guide and **B** again returns to gameplay. The worker continues while
Nexia PC stays active. Up to two games download at once. Additional games
wait in order for an available slot. Highlight a waiting game and press **Y** for **Download this next** to move it to the front of the waiting list. Reopen Downloads to see each game’s progress
or select a game and press **X** to stop its transfer. If the list is empty, the signed-in library has no other games
available for installation through its background-capable Steam provider.

## Quick settings and performance

In the experimental Steam build, hold **Menu + View**, select **Quick settings** and press **A**. The sidebar leaves the game visible. Use the D-pad or left stick to move, Left and Right to adjust a value and **B** to go back.

- **Look speed** updates the active player’s mapped right-stick profile in 5% steps. A native camera shows **In game** and uses the title’s own sensitivity.
- **Game mixer** adjusts shared DirectSound and 32-bit waveOut audio, including mute at 0%. It retains the game’s own sound balance. Titles with their own audio engine can use their in-game settings.
- **Performance** turns on a top-right HUD during gameplay. The option starts off at each launch. The HUD shows average FPS across up to 120 successful guest frame intervals, the latest frame time and the 95th percentile. Its graph shows the last 60 intervals. Grid lines represent 16.7 and 33.3 milliseconds. A warning-colored bar reaches the 50-millisecond graph ceiling. App memory use and remaining space within the console’s app memory limit are shown when the system supplies them.
- **Downloads** opens the current in-game install queue. **B** returns to the sidebar.

The HUD measures guest swapchain presentation cadence. The launcher, keepalive refreshes and failed presentations do not enter the sample window. Graphics paths that bypass the guide compositor can still provide timing when they present through the guest swapchain, but cannot display the sidebar or HUD. Series X gameplay and audio still need verification.

Background installs briefly yield when the guest frame intervals become uneven. The worker slows only after Steam has released its metadata session. Regular frame pacing, including a steady 30 FPS cap, leaves downloads alone. A missing or stale frame sample clears the signal. Dashboard and compatible game views show brief notifications for controller connections and completed installs or file checks.

## Opening it

Hold **Menu + View** (Start + Back) together while a game runs. `OverlayPollChord` toggles `g_overlayOpen` on the rising edge of the chord and logs `OVERLAY open (Start+Back)` / `OVERLAY close (Start+Back)`. The same chord closes it. The overlay does not exist in the launcher itself.

It also opens itself in two cases: when an invite arrives (the incoming-invite panel) and when the game asks for its invite dialog (the friends panel).

## Navigating a game's own menus

Open the game's menu first. Hold **Menu + View**, then press **A** on **Game controls**, the first item. The active mode is highlighted and marked **Active**. Move with the D-pad or left stick. **A** applies the selected mode and returns to the game. **B** returns to the guide with the current mode intact.

- **Menu focus** sends keyboard navigation to the running game. Use the D-pad or left stick to move, **A** to select, **B** to go back, and **LB/RB** to change tabs where the menu accepts those keys.
- **Virtual pointer** provides a fallback for menus that require mouse input.
- **Game profile** restores the title's normal controls, including native controller input or its selected remapping profile. Reopen **Menu + View → Game controls** and choose this when you finish using a menu.
- **Game profile remapping** toggles the existing saved remap setting and leaves the picker open.

Menu focus and Virtual pointer last for the current game session. Titles choose which navigation keys their menus support.

## What it contains

| Panel | Contents |
|---|---|
| Menu (`kOvlMenu`) | Game controls, Quick settings in the experimental Steam build, Input settings, Invite friends (only when the Steam runtime is provided to this game), Downloads in the Steam build, return to the launcher |
| Game controls (`kOvlGameControls`) | Game profile, Menu focus, Virtual pointer, and the saved profile’s remapping switch |
| Input hub (`kOvlInputHub`) | Profiles, Layout, Options |
| Profiles (`kOvlProfiles`) | Choose, create, duplicate, rename, delete a pad-to-keyboard profile |
| Layout (`kOvlLayout`), Bind (`kOvlBind`) | Bind each control to a key or mouse action, using a d-pad on-screen keyboard |
| Options (`kOvlOptions`) | Sensitivity, invert Y, dead zone |
| Friends (`kOvlFriends`) | Friends list; A sends one invite to the hosted lobby |
| Incoming (`kOvlIncoming`) | Accept or decline an invite |
| Confirm | "Leave this game?" before returning to the launcher |

Profiles are described in [input.md](input.md). Invites and the friends list come from the Steam add-on; see [../steam/README.md](../steam/README.md).

The D-pad and left stick move one selection at a time. Held directions repeat. **A** selects and **B** goes back one level. In Input settings, **LB** and **RB** switch between Profiles, Layout, and Options. On Layout, left and right change the button-combination modifier. On Profiles, select **Create profile** to add a profile. Buttons held through a page change or controller reconnection must be released before they can activate an item. Back takes priority when pressed with A.

## How it is drawn

The overlay does not draw text while the game runs. This is the important design constraint, learned the hard way: once a guest has started rendering on the shared device, Direct2D text drawn on it loses its glyphs after the first frame or two (solid fills still work). So:

1. **Everything is baked up front.** `OverlayBakePanels` runs in `LuiInit`, before any game exists, and paints every panel in every selection state into its own texture (`OverlayPaintMenu`, `OverlayPaintConfirm`, `OverlayPaintInputHub`, ... via `OverlayBakeTo`). Opening a panel or moving the selection picks a different pre-made texture.
2. **Dynamic rows are baked without Direct2D text.** Friend names and profile names are not known at init. Those rows are rasterised off the device (`OverlayGdiBakeRow`, falling back to `OverlayWicBakeRow`) into small fixed-size textures.
3. **Presentation is a copy.** In the present path, after the guest's frame has been copied to the back buffer, `OverlayBlit` copies the current panel texture to the centre of the frame with `CopySubresourceRegion`, then copies row textures onto it at fixed offsets. It never copies the whole UI texture, which would erase the game.

Consequences of "copied, not blended":

- The panel is fully opaque and rectangular: 920x540, centred. There is no transparency, no rounded outer corner, no dimming of the game behind it.
- Row and keycap textures are filled edge to edge for the same reason; a rounded corner would show as a hole.
- Text on the panel uses the on-panel colour roles, never the on-background ones.
- The panel's geometry (`kOvlW`, `kOvlH`, `kOvlRowX`, `kOvlRowY0`, `kOvlRowH`) is fixed in code and shared by the paint and blit steps. A theme changes how the overlay looks (colour, type, radius, gloss, keycaps) but not where things are.

## Themes and the overlay

Because the panels are bitmaps painted with one theme's brushes, a theme change must repaint them. `LauncherRebakeOverlay` does that and is called after a theme switch and after a text-size or safe-area change. It can only run while the launcher owns the device, which is why themes cannot be changed in-game and why the overlay has no theme control. `OverlayRebakeMenuIfStale` rebakes the menu if the "Invite friends" row appears or disappears between sessions.

The Nexia Console layout uses a steel header and command band, a lime focus blade on menus, and a matching accent strip on profiles, bindings, options, and friends rows. The other layouts retain their existing guide treatment and use their own theme colors and typography. Add new guide pages using the frame, controller hints, and row helpers in `src/loader/gh_ui_guide.h`. Textures and copy positions must use the same pixel bounds.

## Input while it is open

- The overlay reads the real pad state itself.
- The game is served a neutral pad on both XInput and Windows.Gaming.Input while `g_overlayOpen` is set, so menu navigation does not also drive the game. Zeroing XInput alone is not enough; some engines read only the other surface.
- Synthetic keys from the active remap profile are released on open (`GhInputReleaseAll`).
- Buttons already held when the overlay opens (the chord itself) are ignored for the first frame.

## Returning to the launcher

"Return to Nexia PC" ("Return to Greenhouse" on a stock build using a stock theme) asks for confirmation, then sets `g_overlayQuitNow`. The loader ends the session and asks the system to restart the app, so the launcher comes back in a fresh process.

## Limits

- Fixed size and position; not scaled to the game's resolution beyond centring.
- Opaque panel; no blending with the game.
- Live text, quick settings and the performance chart are rasterized offscreen on the UI thread. The presentation thread copies a ready texture. Long labels use the theme’s text trimming.
- The UI harness previews the guide menu, input hub, profiles, and return confirmation with fixture data. Device validation covers texture upload and composition with the game.
- The game keeps running underneath; the overlay does not pause it.
- If a game's frame is not reaching the screen at all, the overlay will not either, since it rides on the same present.

See also [../reference/known-limits.md](../reference/known-limits.md).

## On-screen QR codes

QR codes appear on `GH_PAGE_QR` pages (see [ui-and-layouts.md](ui-and-layouts.md)), all in the launcher, never in the overlay:

| Page | What the code carries | Who encodes it |
|---|---|---|
| Sign-in (`LuiDrawLogin`) | A sign-in challenge URL from an add-on | The add-on hands the host a ready module matrix through the sign-in screen callback of the add-on ABI; the host only draws it |
| From a PC (`LauncherFromPc`) | `http://<console-ip>:<port>/` | The launcher, `LuiQrMatrix` |
| Manage from anywhere (`LauncherRemote`, `GH_REMOTE_RELAY` builds only) | A pairing link with a one-time secret in its fragment | The launcher, `LuiQrMatrix` |

`LuiQrMatrix` uses the vendored `qrcodegen` library (`corpus/vendor/qrcodegen/`, MIT licensed) at medium error correction and returns one byte per module. `GhUiQrVM` carries `modules` and `size` (at most 177, QR version 40; anything larger draws the text alone). `GhUiQr` draws integer-scaled black squares on a white panel with the standard quiet zone, using the fixed `white` and `black` roles that themes cannot change, so a code scans under every theme. `GhUiQrVM::expired` lets a page show that a code is no longer valid.

Sign-in challenges rotate. The sign-in page re-encodes whenever the add-on supplies a new matrix; a stale code on screen will not work.

### Rule: a QR code is a short-lived credential

Treat every QR image, and the URL inside it, like a password that expires soon:

- Never save a screenshot or generated image of a live QR code into the repository. `.gitignore` already excludes `steam_qr*.png` and `gh_qr*.png`; do not work around it.
- Never write the encoded URL or the pairing secret to the diagnostic log, a bug report, or a chat. Log that a code was shown, not what it said.
- Do not put a live code in documentation or test fixtures. Use an obviously fake URL.
- The UI harness's `qr` page uses fixture data for exactly this reason.

The same applies to anything a scan produces. Sign-in tokens stay inside the add-on and are never shown or logged by the host.
