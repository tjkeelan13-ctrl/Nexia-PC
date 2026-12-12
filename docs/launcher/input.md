# Input

What this covers: how the launcher and a running game receive controller, keyboard and mouse input; the synthetic pad file used for remote testing; the on-screen keyboard; pad-to-keyboard profiles.
Where the code is: pad polling, `KM_OnKey`, `KM_OnPointer` and `PollSyntheticPad` in `src/loader/guest_loader.cpp`; profiles in `src/loader/gh_input.h`; page loops in `src/loader/launcher_ui.h`.

## One pad state

The process keeps a single `XINPUT_GAMEPAD`, `g_padState`, guarded by `g_padMutex`. Everything reads it: the launcher's pages, the overlay, and the XInput and Windows.Gaming.Input surfaces served to the game.

- The real controller is read through Windows.Gaming.Input on a dedicated thread (`GhPadPollProc`, about every 16 ms; `PollGamepadOnUi` only starts it). It is not read on the UI thread because a single device call has been seen to block for over a minute, and a blocked UI thread ends the app.
- Each real poll holds the controller returned by the current enumeration. A removed controller produces a neutral snapshot. A failed collection or reading is retried after 250 ms, doubling up to four seconds on repeated failures. Reconnecting in the launcher, guide or a game uses the newly available WGI object.
- `PollSyntheticPad` merges the synthetic pad (below) on top.

## In the launcher

Page loops call `LuiEntPressed(prev)`, which pumps CoreWindow events, polls both pads, and returns the buttons newly pressed this frame. The wall's own loop adds:

- Left stick as a d-pad, with a 160 ms repeat gate.
- Row-wise movement under multi-column layouts (see [ui-and-layouts.md](ui-and-layouts.md)).

The launcher is controller-first. A USB keyboard is supported for one thing: typing on the wall filters the library (`PickerOnChar`), Backspace deletes, Escape clears. The launcher has no mouse navigation.

### On-screen keyboard

Y on the wall opens search. The launcher creates a `CoreTextEditContext` and shows the system input pane (`PickerOskEnsure`, `PickerOskShow`, `PickerOskHide`). While the pane is open, printable text arrives through the text context's update events and the raw character path is ignored, so a character is never counted twice; Backspace still arrives as a key. B closes the pane.

The overlay has its own small d-pad keyboard, baked as textures, for renaming profiles and picking a key to bind. It cannot use the system pane's drawing because of the overlay's rendering constraints ([overlay.md](overlay.md)).

## Gotcha: controller buttons also arrive as keys

On the console, the shell reports every controller button a second time as a CoreWindow key event, with virtual keys `0xC3` to `0xDA` (the `VK_GAMEPAD_*` range; A is 195). This applies to a real controller and to buttons sent through the Device Portal's remote input.

A desktop controller never produces key messages. If these are forwarded to a game as `WM_KEYDOWN`, some games conclude the player is on keyboard and mouse and then ignore the controller. So `KM_OnKey` drops that range while a guest is running and logs once:

```
INPUT km: controller key vk=195 withheld from guest (pad goes via XInput/WGI)
```

If a game ignores the real controller but responds to the synthetic pad, look for `INPUT km: first keyboard event vk=` in the log before blaming the game. Tests run with the controller switched off do not exercise this path.

Other keys and pointer events are forwarded to the guest as window messages (and as raw input when the title's settings ask for it); see [../architecture/overview.md](../architecture/overview.md).

## The synthetic pad: `ghpad.txt`

A test hook that needs no controller. Upload a small text file named `ghpad.txt` to the app's LocalState (see [../deploying.md](../deploying.md) for uploading files). The loader checks for it about every 200 ms, deletes it, and holds the described state for a fixed time. One upload is one press and release.

Tokens are case-insensitive, separated by spaces or commas; ASCII or UTF-16.

| Token | Effect |
|---|---|
| `A` `B` `X` `Y` `LB` `RB` `LS` `RS` `START` `BACK` | Buttons (`LS`/`RS` are stick clicks) |
| `LT` `RT` | Triggers, fully pulled |
| `DUP` `DDOWN` `DLEFT` `DRIGHT` | D-pad |
| `UP` `DOWN` `LEFT` `RIGHT` | Left stick, full deflection |
| `LX=<n>` `LY=<n>` `RX=<n>` `RY=<n>` | Raw axes, -32768 to 32767, +Y is up |
| `T=<ms>` | Hold time. Default 400, clamped to 50 to 5000. |

Examples: `A T=120` is a short A press; `DDOWN` is one d-pad step; `START BACK` opens the overlay.

Things that catch people:

- `DOWN` is the **stick**, `DDOWN` is the **d-pad**. Menus that only read the d-pad ignore `DOWN`, and menus that treat the stick as analogue may move several steps on one `DOWN`. Use the `D*` tokens for menu navigation unless you are testing the stick.
- `T=` is clamped. A request for a 10 second hold gives 5 seconds; send it again for longer.
- The file is polled, so two uploads less than about 200 ms apart can collapse into one. Wait for the hold to end before sending the next.
- After the first pulse, pad slot 0 stays "connected" with neutral state for the rest of the process (`g_synSticky`). Engines that look for controllers only every few seconds, or only at startup, would otherwise never see a pad that existed for 400 ms. Each change of connected state is also announced to the game the way a plugged-in controller would be.
- The log line `INPUT synthpad fire btn=0x.... hold=...ms` confirms a pulse was read.

Unknown tokens are ignored without an error, so a typo is a silent no-op.

## Using a controller in a game's own menus

In Half-Life, Garry’s Mod, Half-Life 2 and Portal, the recommended profile can switch to menu controls when the game shows its cursor. Press **A** to select, **B** to go back, and use the **D-pad or left stick** to move the game’s highlight. Use **LB/RB** on a tabbed screen. The game determines which items accept keyboard focus. Once the game hides its cursor, the recommended profile restores its gameplay controls.

For a game that draws its own menus without reporting a cursor, open the game’s pause or settings screen and hold **Menu + View**. Choose **Game controls → Menu focus**. This also works with a saved native-controller layout. When you resume play, choose **Game controls → Game profile**. If a page accepts clicks only, choose **Pointer** instead.

The menu layer sends arrow keys for movement, Enter for A and Escape for B. The Source presets send Left and Right on the bumpers because VGUI uses those keys to change the active tab. Other presets send Ctrl+Shift+Tab and Ctrl+Tab. In **Settings → Controls**, choose the game, player and **Stick and menu settings → Previous / next tab keys** to change that choice. Save the layout for that player. A game with custom shortcuts may handle the same keys differently. [Source VGUI property sheet](https://github.com/ValveSoftware/source-sdk-2013/blob/master/src/vgui2/vgui_controls/PropertySheet.cpp)

## Pad-to-keyboard/mouse profiles (`gh_input.h`)

Many PC games expect a keyboard and mouse. A profile maps controller inputs to keys, mouse buttons, the wheel, or cursor movement, for the running game only. Choose **Settings → Controls**, select a game and open Player 1 or Player 2. **Save and use for this game** selects that personal layout for the next launch. **Save without switching players** keeps the current selection. During play, **Menu + View → Input settings → Layout** edits the active layout immediately.

- Sources (`GH_SRC_*`): `A B X Y LB RB L3 R3 DU DD DL DR START BACK LT RT LS RS`.
- Targets (`GH_TGT_*`): `none`, `mouse_left`, `mouse_right`, `mouse_middle`, `wheel_up`, `wheel_down`, `mouse` (a stick moves the cursor), `wasd`, `arrows` (a stick presses four keys), `key <vk>` (a letter, a digit, or a numeric virtual-key code).
- **Native + bumper wheel** maps each bumper press to one mouse-wheel detent. The guest receives it through window messages and Raw Input.
- **Native + Half-Life look** maps the right stick to mouse aim and leaves movement, triggers and buttons under the game’s native controller support. Choose this for a game that accepts a controller and mouse together. In **Settings → Controls**, choose the game and player, open **Preset**, select **Native + Half-Life look**, then **Save and use for this game**. During play, it’s also available under **Menu + View → Input settings → Profiles**.

Profile file format, one per file in `LocalState\gh_input\profiles\<id>.txt`:

```
id 0a1b2c3d00000001
name My shooter
sens 100
invert 0
dead 8000
bind LS wasd
bind RS mouse
bind A mouse_left
bind X key R
chord LB X wheel_up
menu 1
precision 1
```

`sens` is 25 to 200, `dead` is 0 to 30000. Lines starting with `#` are comments.

**Button combinations** assigns one hold modifier and an additional action to each digital button or trigger. For example, hold LB and press X to scroll up while tapping X alone still reloads. A mapped modifier's own action fires on release when tapped alone. Using it as a modifier consumes its tap. An unbound modifier is reserved for combinations. Menu + View always opens the guide. In the in-game layout editor, move left or right to cycle the modifier, including the ordinary unmodified layer. LB and RB switch between the three input settings tabs.

**Stick and menu settings** separates the left-stick movement threshold from the right-stick look threshold. Older custom layouts continue using their saved single deadzone unless you set a separate look value. The recommended Half-Life, Garry’s Mod, Half-Life 2, Portal and original Counter-Strike presets share Half-Life’s roughly 9% radial look deadzone. The left stick has a separate movement threshold. Digital walking waits for a centred stick after launch, reconnect, guide use or a live binding change. A lower release threshold keeps small fluctuations from toggling a direction.

**Half-Life** maps RT to the game's jump action and the left stick to movement. Nexia reads supported plain `bind`, `unbind` and `unbindall` records in the game's local `valve/config.cfg` and refreshes changed settings while playing. With no saved config, RT sends Space and the left stick sends WASD. A saved unbound jump emits no key. Scripts and aliases remain under game control. For literal keys, choose them individually in the editor. For native controller bindings, select **Native game controls**.

To change mapped right-stick look speed while playing, hold **Menu + View** to open the Nexia guide, then choose **Input settings → Sensitivity & options → Look / pointer speed**. D-pad Left and Right adjust the active layout in 5% steps. This changes Nexia’s stick-to-mouse output immediately and saves the setting for that layout.

Within the game's own options, try Left or Right on a focused tab. Valve’s published VGUI property sheet handles both directions and wraps tab selection when keyboard navigation is enabled. The retail Half-Life tab behavior still needs a console check. For a page that requires pointing, click the right stick in menu focus mode. Moving this pointer past either horizontal screen edge in Half-Life brings it in from the opposite side, so you can approach the Mouse tab without passing over Keyboard. Holding A to drag a slider keeps the pointer clamped. [Valve VGUI property sheet](https://github.com/ValveSoftware/source-sdk-2013/blob/master/src/vgui2/vgui_controls/PropertySheet.cpp)

**Garry’s Mod** keeps A as the primary mouse button and RT as Space. Its keyboard menu can reassign those inputs. LB sends one scroll tick up, RB one down. On both presets, when the game shows its cursor, the D-pad and left stick select menu items. A confirms and B backs out. Click the right stick for the precision pointer on a mouse-only page. Click it again or press a D-pad direction to return to selection. The game owns the highlighted item. When it hides its cursor for gameplay, the left stick and right stick return to movement and aim. Mapped gameplay aim accumulates small right-stick movements over elapsed time, including diagonals. Turning and strafing use separate inputs. Half-Life 2 and Portal use WASD movement and Source menu navigation in their recommended presets. Simultaneous strafe and aim, menu visibility and focus in each game still need Series X verification.

The guest starts with the active player’s saved choice, followed by the existing Player 1 legacy selection, the title default, and finally the prior global fallback. A saved native or customized layout takes precedence. A saved copy of the unmodified Classic FPS preset uses the version for the current title. A missing profile file falls back to the title default. To follow future title defaults, choose **Preset → Recommended for this game → Save and use for this game**. The local diagnostic log records the selected player slot, built-in preset or custom status and selection source.

Nexia PC saves private profile choices in `LocalState\gh_input\seats\`. It keys Steam games by app ID and local games by a hash of the launcher entry, including the executable. Each game has two personal layout slots and one active choice. Player 1 inherits an existing selection from `gh_input\active.txt` until the player saves a scoped choice. Otherwise the title default applies, followed by the existing legacy fallback. The two personal layouts share the guest’s existing local controller route. Simultaneous two-player guest routing remains an independent workstream.

At run time `GhInputApply` (called from the UI pump) turns the pad state into synthetic key and mouse events. Controls a profile binds are hidden from the game on both pad surfaces (`GhInputMaskXInput`, `GhInputMaskWgi`), so a bound button does not act twice. Menu + View held together is never forwarded, because that chord belongs to the overlay. All synthetic keys are released when the overlay opens or the profile is switched off (`GhInputReleaseAll`).

Developer knobs touching input (`gh_pad_poll_ms.txt`, `gh_pad_ui_poll.txt`) are listed in [../reference/knobs.md](../reference/knobs.md).

## Experimental Universal Input Engine

The in-game guide uses the shared menu controls on every panel. Set
`LocalState\gh_universal_input.txt` to `1` and restart to enable per-player
alternate buttons on the **Input settings** hub. The D-pad
and left stick move focus without a virtual mouse. A opens the selected item
and B goes back. The hub ignores input held on entry or reconnection until it
is released, and repeats directions after a short hold.

The hub reads an optional, bounded JSON profile on entry. Files go under
`LocalState\gh_universal_input\` with names such as `steam-220-p1.json` for a
Steam application. Local games use `local-<input-game-key>-p1.json`, with the
same decimal game key reported by the existing input-profile loader. The file
name also separates player slots with `-p1` and `-p2`. Only player one drives
the hub in this pilot.

```json
{
  "schema": "nexia.menu-input/1",
  "openAlternate": "X",
  "backAlternate": "Y",
  "stickNavigation": true
}
```

All three settings are optional. The alternate buttons can be X or Y and must
be distinct. A and B remain available. An absent or invalid profile uses
stock bindings. The hub alone reads these alternate bindings. Guest controls continue to follow
the selected game profile. Host coverage is available via
`toolchain/test_gh_universal_input.sh`. Xbox validation is pending.

## Experimental controller assignment

Set `LocalState\gh_nexia_pad_roster.txt` to `1` and relaunch to opt into the
controller roster. Open the in-game overlay’s **Input settings** hub. On the
physical controller you want to assign, hold Menu and press D-pad left for
Player 1 or D-pad right for Player 2. The hub shows connection status and
confirms a claim. Claiming an occupied slot from the other assigned controller
swaps the assignments.

The background WGI poller discovers up to four candidates and reserves two
player slots for the current process. Enumeration order changes preserve
assignments. Disconnect publishes neutral state and keeps the slot reserved.
Reconnection restores the assignment when WGI identifies the same controller.
The identity used to recognize a reconnect stays in the poller and never enters
the profile, ZIP, or diagnostic log.

The roster is a platform assignment experiment. Legacy guest input continues
through its existing single-seat route. No roster snapshots are delivered to a
guest, and two-player gameplay and guest-instance routing remain pending.
The experiment keeps WGI on the background thread even when the legacy
`gh_pad_ui_poll` override is enabled. Run
`toolchain/test_gh_pad_roster.sh` for host coverage. WGI discovery, gestures,
and reconnect behavior still need a Series X smoke test.


### Focus and hover

Moving the D-pad or left stick lifts the focused dashboard card, cover, menu row, or choice and extends its accent edge over 150 milliseconds. A USB mouse moving across a control uses the same visual feedback wherever CoreWindow supplies pointer coordinates. A activates the controller selection. The in-game guide reveals selected rows and binding keys from their cached textures. It performs the extra texture copy only during a transition while the guide is visible.

Nexia PC reads the system animation preference at startup. Set `gh_ui_motion.txt` to `0` in LocalState to use stationary focus and hover cues, or `1` to enable transitions. [Display settings](../reference/knobs.md)

## Calibrate stick drift

Open **System → Console tools → Stick calibration**, release both sticks, and press **A**. Two live plots show the physical controller's axes. Nexia samples at least 25 new readings over two seconds and stops if the controller disconnects, readings stall, or either stick moves beyond the rest range. The movement recommendation uses the larger left-stick axis. The look recommendation uses radial right-stick drift. Both include two percentage points of clearance.

Press **X** to measure again or **A** to choose a game and player. **Save and use for this game** applies the measured thresholds to that player's mapped movement and look. **B** discards an unsaved draft. The same measurement is available under **Controls → game → player → Stick and menu settings**. Games using native sticks manage their own deadzones. Raw controller samples stay in memory.
