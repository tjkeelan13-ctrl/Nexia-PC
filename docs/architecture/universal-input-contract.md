# Universal Input Engine contract

Status: **proposed v1 contract**. This document defines the boundary that the
concurrent input workstreams should share. It does not claim that the described
multi-player, Steam Input, overlay, or profile features are implemented.

The current loader has useful pieces rather than one universal engine: a single
Windows.Gaming.Input pad state, XInput and WGI guest surfaces, synthetic window and
raw-input delivery, a controller-first launcher, and one active pad-to-keyboard and
mouse profile in `gh_input.h`. The 32-bit track also has a narrow, title-specific
`SteamInput006` implementation. This contract preserves those working paths while
providing seams for multiple players, native-feeling menus, and additional guest
input APIs.

The implementation must not depend on Steamworks SDK headers, libraries, or copied
documentation. Any Steam-compatible surface must be derived from clean project
interfaces and behaviour observed from legally supplied guest calls.

## Design rules

- Poll physical devices away from the CoreWindow/UI thread.
- Keep device discovery, player assignment, mapping, and guest delivery separate.
- Represent inputs as normalized snapshots and actions before translating them to
  XInput, WGI, raw input, keyboard, or mouse events.
- Store application choices independently from player choices.
- Treat the virtual mouse as an explicit fallback, never the universal default.
- Keep incomplete backends behind feature flags and default them off until tested.
- Make routing decisions observable without logging identity, device serials,
  account data, credentials, or raw user text.

## Stable data model

The names below describe the stable semantic boundary. Concrete C++ types may be
header-only structures in a future `src/loader/gh_universal_input.h`, with a pure,
host-testable half and a Windows IO half.

| Type | Required fields and meaning |
|---|---|
| `DeviceId` | Process-local opaque integer. It must not expose or persist a hardware identifier. |
| `PlayerId` | Stable logical slot `0..N-1` for the current launch. v1 requires two independent slots. |
| `DeviceSnapshot` | Connection generation, monotonic sample sequence, buttons, triggers, both sticks, and sample time. Axes are normalized to `[-1, 1]`; triggers to `[0, 1]`. |
| `ActionId` | Versioned, case-sensitive UTF-8 action name scoped to an application profile. Unknown actions are valid and remain unbound. |
| `ActionState` | Digital state and edges, or one-/two-dimensional analog values, plus active/source metadata. |
| `AppProfileId` | Application key plus profile schema version. The key may be a known app id or a non-reversible folder hash, matching current practice. |
| `PlayerProfileId` | User-selected local profile id. It must not contain an account name or other personal data. |
| `RoutingContext` | Application key, player slot, active UI/gameplay layer, focused guest instance, overlay state, and enabled backend flags. |

Snapshots are immutable after publication. The polling thread publishes a new
snapshot; consumers read the latest complete generation without calling WGI. A
disconnect publishes a neutral snapshot and increments the connection generation so
engines that enumerate only on device changes can be notified.

## Required interfaces

### Device discovery and sampling

`EnumerateDevices()` returns connected process-local `DeviceId` values.
`ReadSnapshot(DeviceId)` returns the most recent complete snapshot without blocking.
`SubscribeDeviceChanges()` reports connect/disconnect generations. The existing WGI
poll thread can initially implement these calls for one device; a second-player
implementation must not add a second independent polling stack.

Synthetic test input is another device provider, not a bypass around routing. Its
events pass through the same normalization, assignment, profile, and diagnostic
layers as a real controller.

### Player assignment

`AssignDevice(DeviceId, PlayerId)` owns a device for a launch or until explicit
reassignment. `UnassignDevice` neutralizes the old route before releasing it.
`AssignmentFor(DeviceId)` and `DeviceFor(PlayerId)` are read-only queries.

No input may leak from one player slot to another. Opening the overlay may mask the
assigned player's guest delivery, but must not neutralize another player. A future
multi-device provider may support multiple devices per player; v1 may enforce one
device per player as long as the interface does not encode that limitation.

### Profile resolution

`ResolveProfile(app, player)` returns one immutable mapping compiled from:

1. the player's saved choice for that application;
2. an application default supplied by title data;
3. a platform default that preserves native controller delivery.

Application profiles define available actions and backend policy. Player profiles
define bindings, dead zones, sensitivity, inversion, response curves, and optional
accessibility transforms. Saving one player's edits must not modify another player's
profile or the title default.

The existing `gh_input/profiles/*.txt` and `active.txt` formats remain readable during
migration. A replacement schema must use a versioned identifier, bounded parsing,
unknown-key tolerance, atomic replacement, and no executable content.

### Layers and action routing

`Evaluate(snapshot, profile, layer)` produces action states. Required layers are:

- `platform`: dashboard, library, dialogs, and global chords;
- `overlay`: in-game controller configuration and diagnostics;
- `menu`: title-menu navigation;
- `gameplay`: movement, camera, and title actions;
- `virtual_mouse`: optional pointer fallback.

The platform layer reserves only documented global chords. Consuming an action in a
higher-priority layer masks the corresponding physical control from lower guest
surfaces to prevent double activation, matching the current XInput/WGI masking rule.
All synthesized keys and mouse buttons are released on layer, profile, focus, or
instance changes.

### Menu navigation

The common menu action set is `navigate_up`, `navigate_down`, `navigate_left`,
`navigate_right`, `accept`, `back`, `page_previous`, and `page_next`. Digital edges
must be deterministic. Analog navigation uses a dead zone, initial repeat delay, and
repeat interval defined by the profile. One physical motion must not produce both an
analog and digital step unless the profile explicitly requests it.

Backends may deliver menu actions through a native game action, XInput, keyboard,
raw input, or a bounded click target. Pointer emulation is a fallback backend, not a
property of the common menu action set.

### Gameplay movement and camera

`move` and `camera` are independent two-dimensional analog actions. `move` preserves
native left-stick magnitude where the selected guest backend supports analog input.
`camera` sends right-stick magnitude through the native game action or controller
surface when available. Mouse-delta translation is allowed only for an application
profile that selects it and must apply its own sensitivity, dead zone, response
curve, inversion, and frame-time-aware accumulation.

Mapping `move` to WASD is a compatibility fallback and necessarily loses analog
magnitude. The active diagnostic route must distinguish `native_analog`,
`steam_action`, `xinput`, `wgi`, `raw_mouse`, and `keyboard_fallback` so a report does
not describe digital fallback as native analog support.

### Guest backend adapters

Adapters consume evaluated actions; they do not discover devices or read profile
files themselves.

| Adapter | Contract |
|---|---|
| XInput | One independent state per assigned player slot; preserve packet/change semantics and neutralize masked controls. |
| WGI | Merge or mask only the addressed player/device route; never call WGI from the UI thread. |
| Window/raw input | Deliver to the focused guest instance and its owning thread using the existing synthetic queue rules. |
| Keyboard/mouse | Track synthesized-down state and guarantee release on every route transition. Cursor visibility follows layer policy. |
| Steam-compatible actions | Resolve controller and action handles to the same normalized action graph; unknown actions remain inactive rather than acquiring guessed bindings. |

Focus is explicit in `RoutingContext`. Each local game instance has its own delivery
queue, focused synthetic window, player assignment, and synthesized key/mouse state.
Instance isolation must be demonstrated before enabling two-player delivery.

## Steam Input boundary

Official Steam Input integration, `ISteamInput` compatibility, and importing Steam
controller configurations or community layouts are **research targets**, not current
capabilities.

The compatibility adapter may expose only interface versions and calls established
by this project's clean implementation work. It must not import the Steamworks SDK,
claim access to community configurations without a supported lawful interface, or
guess a game's action bindings. Configuration import must be a separate, bounded
parser that converts supported inputs into the common profile schema and records the
source and unsupported fields. Failure to import must leave the previous profile
unchanged.

The current 32-bit `SteamInput006` path is a narrow compatibility implementation for
an observed title and fixed action table. It is evidence that an adapter is possible,
not the universal contract and not proof of general Steam Input compatibility.

## Overlay contract

The controller configuration overlay edits a draft profile, previews evaluated
actions, and commits or cancels atomically. It must be fully controller-operable and
must show application, player slot, selected device, active layer/backend, and any
fallback in use. Opening it masks only the controlling player's guest actions and
releases synthesized outputs. A failed save keeps the previously active profile.

Cursor policy is layer-owned: hidden during native controller gameplay, visible only
when a mouse/pointer layer is selected, and restored predictably on overlay or menu
transitions.

## Feature flags

Experimental work is independently gated so unrelated modules can ship and regress
separately. Proposed flags are semantic; their final knob names must be added to
`docs/reference/knobs.md` when implemented.

| Flag | Default until verified | Scope |
|---|---|---|
| universal routing | off | Routes existing pad delivery through the common snapshot/action graph. |
| multi-player routing | off | Enables more than player slot 0. |
| native menu actions | off per title | Selects controller-first menu delivery instead of fallback pointer input. |
| Steam-compatible actions | off per title | Enables the clean compatibility adapter. |
| configuration import | off | Enables supported external-layout import. |
| virtual mouse fallback | explicit per profile | Enables right-stick pointer or mouse-delta translation. |

Flags must not change the existing Greenhouse path when disabled. Every diagnostic
session records resolved flag values once.

## Diagnostics

Use one searchable `INPUT` prefix and bounded transition logging rather than per-frame
logs. The centralized diagnostic record must include:

- engine/profile schema version and non-personal application key;
- enabled feature flags and selected delivery backend;
- device count, process-local device id, connection generation, and player slot;
- focus/instance changes, layer transitions, profile resolution source, and fallback
  activation;
- first use of each guest input API, counts of delivered/masked events, and releases
  forced during a transition;
- parser or save failures without profile contents or user-entered names.

Never include hardware serials, account identifiers, credentials, tokens, network
addresses, raw keyboard text, or full user profile contents in diagnostics or the
consolidated export.

## Acceptance criteria

The contract is ready to become the default only when tests demonstrate that:

1. Disabled flags preserve the existing launcher and single-player Greenhouse input
   behaviour.
2. The launcher, dialogs, overlay, and supported title menus can be operated without
   a physical mouse or keyboard.
3. Right-stick camera and left-stick movement use native analog delivery where the
   selected backend supports it; diagnostics identify any fallback accurately.
4. The mouse cursor is hidden during native-controller gameplay and virtual mouse is
   enabled only by an explicit profile or title policy.
5. Two device/player assignments remain isolated across menu, gameplay, overlay,
   focus, reconnect, and profile-switch transitions.
6. Application-specific and player-specific edits persist independently and a failed
   parse/save cannot corrupt the last valid profile.
7. Half-Life 2's currently reported working controller and rebinding path does not
   regress, while Half-Life and Garry's Mod can select distinct menu/gameplay routes.
8. Host tests cover normalization, dead zones, action edges/repeat, masking, profile
   resolution, bounded parsing, atomic migration, and forced output release.
9. Console evidence includes the loader version, resolved configuration lines,
   relevant `INPUT` transitions, and observed result. Untested functionality remains
   labelled experimental.

