# Research: touch modifiers, laser colours and grab-all (WayVR vs Frametop)

Wayfinder research for issue #4 (map #1). It feeds the grilling tickets #7 (which modifier on which button touch, and its laser colour) and #8 (one button to move all screens).

Sources, read on 2026-12-07:

- Frametop: this repo, branch `nonspaced` at `211173a7`.
- WayVR: the local fork at `/mnt/vdo_storage/Projects/WayVR Modifications`, branch `nonspaced` at `a8715d7b` (read with `git show nonspaced:<path>`). Its paths below start with "WayVR".
- The WayVR set-up the user ran on the PC: `~/.config/wayvr/` (read only).
- OpenVR SDK header `openvr.h` at v2.15.6 (`0924064`), the one `scripts/openvr.sh` pins (sha256 matched).

Everything below was read in code or config unless it is marked **inferred**. Nothing was run on the headset, SteamVR or the testbench.

## Short answer

- **WayVR's touch functions are mouse buttons, not Alt and Shift.** Touching a face button switches the laser's click mode. On the user's Frame set-up, touching right **B** makes the trigger a right click (orange laser), and touching right **A** makes it a middle click (purple laser). The plain laser is teal, and a "special" mode (scaling during a grab) is red. No WayVR binding sends a keyboard modifier on touch. The user's memory of "Alt and Shift" is most likely these two click modes (**inferred**).
- **WayVR's "grab all" is its default grip.** All screens sit on one shared anchor by default. Gripping any anchored screen with one hand moves the anchor, so every screen moves together. A second hand's grip moves just one screen. Grip is bound to WayVR's own Grab action, which Frametop can't copy because SteamVR's laser toggle and Frametop's controls already use the grip.
- **The Frame controllers report touch on every face button.** The installed `frame_controller` profile gives `a`, `b`, `x`, `y` and `menu` (right) and the d-pad and `view` (left) each a touch component as well as a click (`testbench/docs/controller-inputs.md`). Frametop already reads touch components, without taking them from anyone, through vrserver's web socket (`input/vrws.py`, `TouchTracker` in `input/game_pause.py`). Today it folds them into one "this hand is touched" bit for hand-interaction handoff. It does not bind touch through SteamVR input. Its pointer helper's action manifest binds clicks only.
- **SteamVR draws the controllers' laser on Frametop's panels, not Frametop.** Frametop's screens are OpenVR overlays, and the controllers work them through SteamVR's laser mouse. OpenVR has no call to recolour that beam. Frametop can still show a colour in three ways, all untested on the Frame: its own beam overlay along the controller's tip (WayVR's method), a per-overlay cursor (`SetOverlayCursor`, which replaces the hit "blob"), or a tint on the glows it already draws.
- **Frametop already has a move-all, but no single button for it.** Move All Windows in a panel's bar menu (held) moves every panel in the room and the dashboard's tiles as one (`screens/vrlayoutgrab.cpp`). It takes a tap on the bar, then a hold on the row. `LayoutGrabStart` takes any laser device, so a new trigger for it needs no new move logic. `carry_toggle` (Meta+A, second press = carry-all) needs the 3D mouse, so a controller can't use it.
- **Free for a one-button move-all:** no controller button is mapped by default in Frametop (`controller_buttons` starts empty). The fourth face button's touch is unused if Alt, Ctrl and Shift take three. The best fit with WayVR's feel is "touch the fourth button, then pull the trigger on any panel": the laser goes to the move-all colour, and the trigger starts `LayoutGrabStart` on the panel it hits. Grip stays as it is.

## 1. WayVR

### Actions and bindings

WayVR writes its action manifest and three default bindings into its config folder on every start (WayVR `wayvr/src/backend/openvr/input.rs:369-396`, from `wayvr/src/res/`). The manifest lists bindings for `knuckles`, `oculus_touch` and `vive_controller` only. There is no `frame_controller` entry (WayVR `wayvr/src/res/actions.json`).

Actions that matter here (all boolean except Scroll):

| Action | Meaning in code |
| --- | --- |
| `Click` | Trigger click: press the pointer's current mode's mouse button |
| `Grab` | Grab the overlay under the laser |
| `ClickModifierRight` | While held, the pointer's mode is Right: the trigger sends a right click |
| `ClickModifierMiddle` | While held, the mode is Middle: the trigger sends a middle click |
| `MoveMouse` | Trigger touch. With `focus_follows_mouse_mode` on, the desktop cursor follows the laser only while this is held (WayVR `wayvr/src/overlays/screen/backend.rs:381-383`) |
| `AltClick` | Runs the configured `alt_click_down` / `alt_click_up` commands. It is not a keyboard Alt (WayVR `wayvr/src/backend/input.rs:204-220`) |
| `ShowHide` | Double press: show or hide the overlays |

Each action is read once a frame with `GetDigitalActionData` (WayVR `wayvr/src/backend/openvr/input.rs:217-262`). "Touch" is only a binding input: the bindings file binds a button's `touch` slot to `ClickModifierRight` or `ClickModifierMiddle`. The code never sees whether a value came from a touch or a press.

Default touch bindings in the source:

| Controller | Touch on | Action |
| --- | --- | --- |
| `oculus_touch` | left Y, right B | ClickModifierRight |
| `oculus_touch` | left X, right A | ClickModifierMiddle |
| `oculus_touch`, `knuckles` | trigger (touch) | MoveMouse |
| `knuckles` | left B, right B | ClickModifierRight |
| `knuckles` | left A, right A | ClickModifierMiddle |
| `vive_controller` | trackpad east / west (touch dpad) | ClickModifierRight / ClickModifierMiddle |

### What the user ran on the Frame

The notes in `~/.agents/docs/projects/steam-frame.md` say SteamVR fell back to the `oculus_touch` binding for the Frame controller, and that Frame paths were merged into `~/.config/wayvr/actions_binding_oculus.json`. That file holds (read 2026-12-07):

| Frame input | Binding | Effect |
| --- | --- | --- |
| right `b` touch | ClickModifierRight | trigger = right click, orange laser |
| right `a` touch | ClickModifierMiddle | trigger = middle click, purple laser |
| left/right `trigger` click | Click | left click (in the current mode) |
| left/right `trigger` touch | MoveMouse | |
| left/right `grip` click | Grab | grab, grab-all on an anchored screen |
| left/right `thumbstick` | Scroll (smooth) | scroll; during a grab, push/pull |
| right `y` double, left `dpad_up` double | ShowHide | |
| right `x` | nothing | |

The same file also carries the original Oculus entries (`left/input/y` touch and so on). On the Frame's left controller those paths don't exist (left has a d-pad), so they do nothing (**inferred**). `~/.config/wayvr/actions_binding_frame_controller.json` exists too, with the same right A/B touch bindings, but the manifest doesn't name it, so SteamVR only uses it if it was picked by hand in SteamVR's binding UI (**inferred**; SteamVR's saved binding choice was not checked).

So on the Frame, WayVR used two of the four right face buttons for touch, both for mouse buttons. X's touch and Y's touch were free.

### How a touch becomes a mode

`InputState::post_update` (WayVR `wayvr/src/backend/input.rs:156-200`) sets each hand's `interaction.mode` every frame, but only while the trigger isn't held, so the mode can't change mid-click:

1. `click_modifier_right` held: mode Right.
2. else `click_modifier_middle` held: mode Middle.
3. else Left. (An orientation rule, a hand rolled on its side, could pick Right or Middle, but both flags are hard-coded off.)

The screen overlay maps the hit's mode to a mouse button on press: Right to `MOUSE_RIGHT`, Middle to `MOUSE_MIDDLE`, else `MOUSE_LEFT` (WayVR `wayvr/src/overlays/screen/backend.rs:393-402`). It is a hold, not a latch: the mode lasts while the finger rests on the button.

### Laser colour

WayVR draws its own lasers. `LinePool` (WayVR `wayvr/src/backend/openvr/lines.rs`) keeps one overlay per line, a 2×2 white texture stretched from the controller's pose to the hit point, 2 mm wide, drawn as four faces turned toward the head. Each line gets a colour tint. The palette is fixed in code (a `TODO customizable colors` sits on the OpenXR copy):

| Index | RGB | Used for |
| --- | --- | --- |
| 0 | 1, 1, 1 (white) | not used by a pointer mode |
| 1 | 0, 0.375, 0.5 (teal) | Left: plain laser |
| 2 | 0.69, 0.188, 0 (orange) | Right: touch B |
| 3 | 0.375, 0, 0.5 (purple) | Middle: touch A |
| 4 | 1, 0, 0 (red) | Special: trigger held during a grab (scaling), and a hands-free cursor's vertical arm |

The colour index is `mode + 1` (WayVR `wayvr/src/backend/openvr/mod.rs:293-301`, `lines.rs:66-76`). A line is drawn only while the laser hits an overlay (`populate_lines`, WayVR `wayvr/src/backend/input.rs:404-437`).

### Grip to grab all

- Every overlay has a `Positioning`. Screens take `default_positioning`, which defaults to `Anchored` (WayVR `wlx-common/src/config.rs:96-99`, `wayvr/src/overlays/screen/mod.rs:55`). An anchored overlay's pose is `app.anchor * its own transform` (WayVR `wayvr/src/windowing/window.rs:164`).
- On a grip press over a grabbable overlay, `start_grab` grabs the anchor instead of the overlay when the overlay is anchored, edit mode is off, it's not a float grab, and no hand already holds the anchor (WayVR `wayvr/src/backend/input.rs:817-840`). Moving the anchor moves every anchored overlay. A second hand's grip then grabs only the overlay it points at.
- While the anchor is held (`handle_grabbed`, WayVR `wayvr/src/backend/input.rs:920-975`): the anchor follows the hand at the offset from the press, kept upright and facing the head (`realign`, with `snap_angle_deg`). With right-click touch (B) held it follows the hand rigidly instead, so the set can tilt. The thumbstick pushes it away or pulls it in (`allow_sliding`). Trigger held plus thumbstick scales the whole set, and the laser turns red.
- Letting go of the grip ends it and hides the anchor marker.

So WayVR's touch modifier also changes a grab: B touched during a grab means "free rotation".

## 2. Frametop

### How it reads the Frame controllers today

The Frame controllers aren't host input devices. Only SteamVR sees them, and Steam reads them itself as well, outside SteamVR's bindings (docs/design-input.md, "Input relay", last paragraph; docs/gaze-controllers.md, "What broke it"). Frametop has four paths in:

| Path | What it reads | Takes the input from others? | Code |
| --- | --- | --- | --- |
| SteamVR laser mouse on Frametop's overlays | Laser hover, left/right/middle click, scroll, as overlay mouse events with the device index | No (SteamVR's own) | `screens/vr.cpp:6957-6990` (`VREvent_MouseButtonDown/Up`, `LinuxButton` at `screens/vr.cpp:3111`) |
| Controller tip poses | Where each controller's laser points, with or without SteamVR's laser on | No | `GetComponentState` for the `tip` component, `screens/vr.cpp:231-240` |
| Pointer helper's SteamVR input (mapped buttons) | Click only, one action set per button, 18 buttons | Yes: a mapped button is taken from games and from SteamVR's own overlay input (overlay-global priority) | `pointer/helper/vrbuttons.h`, `pointer/helper/actions/ft_pointer_actions.json`, `pointer/helper/actions/bindings_frame_controller.json` |
| vrserver's web socket (127.0.0.1:27062) | Every component of every controller: click, touch, values, sticks, about 160 messages a second | No | `input/vrws.py`; `ControllerWatch` and `TouchTracker` in `input/game_pause.py` |

What each path is used for now:

- The laser mouse is how controllers click on the screens. Which Frame button is the left, right and middle click is SteamVR's `frame_controller` compositor binding, which isn't in this repo (**inferred**: trigger is the left click; the right and middle buttons weren't checked).
- Mapped buttons: Frametop Settings' Controllers page maps any button but the system button to a relay action (`controller_buttons` in `~/.config/frametop-input.json`). The helper sends `vrbtn right/a 1|0` to the relay (docs/reference-apps.md, Controllers). `keys:` mappings tap a key combination on the press: all keys down, then up. Nothing is held. The list is empty by default (`input/input-relay.py:818`).
- The web socket reader runs the pause gesture (both thumbsticks clicked twice, `input/game_pause.py:84`), gamepad mode's pad and its way out (both grips squeezed 0.3 s), and, with hand interaction on, the touch feed.

### Is face-button touch available?

Yes, as data. Not yet as a Frametop feature.

- The profile: "Each listed button also has a touch component" for both hands' system and bumper, the left's `view` and d-pad, and the right's `menu`, `a`, `b`, `x`, `y` (`testbench/docs/controller-inputs.md`, "Input layout"; the profile's sha256 is recorded there). `thumbrest` touch is SteamVR-internal and an app can't bind it (`testbench/docs/input-readback.md`). `testbench/resources/frame-controller-bindings.json` binds every `touch` slot for the testbench's readback, so SteamVR input will accept face-button touch bindings for `frame_controller`. That file belongs to the testbench, not to Frametop's runtime.
- The web socket: `TouchTracker.feed` keeps every `.../touch` component per device (`input/game_pause.py:217-238`) and only reports `ctl <side> touch 0|1`, any touch on that side, to the pointer helper. The reader only parses touch messages while the touch feed is on (`input/game_pause.py:542`). So per-button touch is one step away: report `/input/a/touch` and the rest by name instead of folding them. `scripts/update-check.py:1026-1030` already warns if a Frame controller stops listing touch components.
- SteamVR input: the helper's manifest binds `click` only. A touch binding there would come at the helper's overlay-global priority, so it would take that touch from games and possibly from SteamVR's own laser (**inferred**). The web socket takes nothing, which is why the relay reads gestures there.

Timing: the web socket path is a separate process (the relay) from ft-screens, which gets the trigger click as an overlay event. A touch that arrives at the relay after the trigger press reaches ft-screens would give the wrong click. In practice the finger rests on the button well before the trigger is pulled, so this is a small risk (**inferred**). ft-screens could close the gap by deciding the modifier at the press from the latest touch state it has heard.

### Keyboard modifiers in ft-screens today

ft-screens already tracks Ctrl, Alt, Shift and Meta held on a keyboard (`ft_vr_key`, `screens/vr.cpp:6529-6537`; `g_ctrl`, `g_alt`, `g_meta` at `screens/vr.cpp:2354-2355`). They already change what a laser does:

- Meta or Alt (per the window-drag setting) plus a click on a floating window or a PC window carries or resizes it without clicking into it (`ModCarry`, `screens/vr.cpp:3183-3204`, `screens/windowdrag.h`).
- Ctrl or Alt during the 3D mouse's carry change its mode: Ctrl keeps the panel's plane, Alt turns it about its centre (`screens/vr.cpp:2450-2460`, `screens/vrcarry.cpp:214`).
- A laser click with any modifier held tells the relay `notap`, so the modifier's release isn't taken as a bound tap (`screens/vr.cpp:6987`).

A touch-held Alt, Ctrl or Shift fed through the same key path (relay, then ft-screens' seat, then `ft_vr_key`) would reach KWin as a real modifier and would get all of the above for free. The G3 Keys model (`docs/charts/G3-input-Keys.tla`, config `Mods`) checks that every key that goes down comes up on the target it went down on. A touch modifier has to keep that rule: a touch that ends while the desktop isn't the target, a pause, the relay restarting.

One hazard: a modifier pressed on touch and released with nothing in between is a lone tap. An Alt tap focuses a window's menu bar in many apps, and the relay's remote-keys notes already call out "Alt's opens a window's menu" (docs/reference-apps.md, Remote PC shortcuts). Two ways round it:

1. **Hold on touch.** Send the key down on touch and up on release, and suppress the tap the way the relay does for bound Meta taps (an F24 press before the release, `input/input-relay.py:60-75`). This is the real "hold Alt" a keyboard gives, so it also works for Alt+scroll and Shift+click ranges across several clicks.
2. **Only around a click.** The modifier goes down just before the laser's button and up after it (in ft-screens, where the click arrives). A touch alone sends nothing. That is simpler and safer, but there's no modifier during hover or scroll.

That choice is for #7.

### Who draws the laser, and what can change its colour

- On Frametop's panels, the controllers' beam and hit dot are SteamVR's laser mouse. `MakeOverlaysInteractiveIfVisible` keeps it on while a panel shows (docs/design.md, "Visibility and VR games"). Frametop's only control over the beam is `dashboard.laserRayWidthScale`, which SteamVR applies only at restart (`pointer/helper/ft-pointer.cpp:2657`; docs/design-input.md), and `VROverlayFlags_HideLaserIntersection` per overlay. The pinned `openvr.h` has no beam colour call or setting (searched for "laser" in v2.15.6).
- The 3D mouse's visible cursor is Frametop's own white dot overlay (docs/design-input.md, "The cursor"). Gaze and hand rays go through the `ft_pointer` virtual controller, so their beam is SteamVR's too.
- Frametop draws its own glows: hover glows on the controls, the resize glow and carry-all's fuchsia border (`UpdateCarryGlow`, `screens/vr.cpp:5025-5118`). It also already knows each controller's laser ray (tip pose) every frame.

Ways to show a modifier's colour, none tried on the Frame:

| Option | How | Cost and doubts |
| --- | --- | --- |
| A. Frametop's own beam over SteamVR's | One thin overlay per hand, a white texture tinted with `SetOverlayColor`, stretched from the tip to the hit point, as WayVR's `LinePool` does. ft-screens has the tip pose and the hit. Textures through `screens/overlaytex.cpp` (never `SetOverlayRaw`, design.md). | Two beams on top of each other, so SteamVR's would have to be hidden or thinned. Width only changes at restart, so a global `laserRayWidthScale` of about 0 with Frametop drawing every controller beam might be needed. That also changes the beam on Steam's and SteamVR's pages, where Frametop doesn't know the hit point. Showing the colour only while a modifier is touched, on top of SteamVR's beam, avoids that. |
| B. Per-overlay cursor | `SetOverlayCursor(panel, cursorOverlay)`: "drawn instead of the generic blob when the laser mouse is pointed at the specified overlay" (openvr.h v2.15.6). Swap a coloured cursor overlay per modifier. | The cursor is per panel, not per laser: two hands on one panel share it. Not used anywhere in Frametop yet. Whether the Frame's dashboard honours it is untested. Only on Frametop's panels. |
| C. Tint what Frametop already draws | A coloured ring or edge glow on the panel the touching hand points at, from the glow code that draws carry-all's border. | Least new code. It's a panel cue, not a laser colour, so it's further from what the user liked in WayVR. |

### Move all screens today

| Way | What moves | Who can start it | Code |
| --- | --- | --- | --- |
| Bar menu, Move All Windows (held) | Every panel in the room (shown or not) and the dashboard's tiles, as one, level, turning about you. Ends on release. | Any laser, the 3D mouse, a hand's ray. Two steps: tap the bar, then hold the row. | `screens/vrbarmenu.cpp:310-313`, `screens/vrlayoutgrab.cpp`, `screens/layoutgrab.h`; docs/design-controls.md, "The grab bar" |
| `carry_toggle`, second press = carry-all | The carried panel on the cursor's ray, the rest follow the head | The 3D mouse only (`error no 3D mouse yet` otherwise) | `screens/vrcarry.cpp:285-317`, relay action `carry_toggle` (`input/input-relay.py:523-527`) |
| `spin_next` / `spin_prev` | Every panel turns about your head to bring the next one to the front | Any mapped button or key | `input/input-relay.py:523-527` |

`LayoutGrabStart(Screen&, int index, TrackedDeviceIndex_t dev)` (`screens/vrpanel.h:505`) is device-generic. It starts a `Drag::Move` by that device on that panel and takes every other panel along. The bar's release catcher ends it (`s.barCarry`). A new trigger for it only has to pick the panel and the device.

### Controls Frametop already uses on the controllers

- Trigger: SteamVR laser left click on panels, bars, menus and resize bands. A press on a bar waits 500 ms before it moves the panel, and a tap opens the bar menu (docs/design-controls.md).
- Grip: per the user, the laser on/off. That's SteamOS/SteamVR's own Frame behaviour. Frametop's code doesn't bind the grip for it (**inferred** from no grip binding in `pointer/helper/actions/` or ft-screens). Frametop uses both grips squeezed 0.3 s only to leave its gamepad mode.
- Both thumbsticks clicked twice: the default pause gesture (read off the web socket, so games see it too).
- Thumbstick: SteamVR's laser scroll on panels.
- System button: SteamVR's dashboard. It can't be mapped in Frametop.
- The 18 mappable buttons: nothing by default.
- Steam's own handling of the Frame controllers (its menus, Quick Access) sits outside SteamVR's bindings. Every press and release Steam sees can knock SteamVR out of laser mode for about 40 ms (docs/gaze-controllers.md). Mapped buttons live with that today. Whether a touch (no press) does the same is unknown (**inferred**: the doc only speaks of presses and releases).

## 3. Shared and different

| | WayVR | Frametop |
| --- | --- | --- |
| How touch is read | SteamVR input actions, bound to `touch` slots in a bindings file. Needs input focus (WayVR is the scene app or an overlay app with focus) | Not used for features. Available from vrserver's web socket without taking anything, and bindable through SteamVR input (takes the input) |
| What touch does | Trigger's mouse button: B = right, A = middle | Nothing yet (one per-hand "touched" bit for hand handoff) |
| Keyboard modifiers from a controller | None | None held. `keys:` mappings tap a combination on press |
| Who draws the laser | WayVR, its own overlays, tinted per mode | SteamVR's laser mouse. Frametop draws the 3D mouse's dot and glows |
| Laser colour per mode | Yes, fixed palette | No (SteamVR's beam has no colour control) |
| Grab | Grip, bound to WayVR's Grab | Trigger hold on a panel's bar (500 ms), hand pinches, the 3D mouse's bar or carry |
| Grab all | Default: grip any anchored screen | Bar menu row Move All Windows (held), or the 3D mouse's carry-all |
| During a grab | Stick push/pull, trigger+stick scale, B touch = free rotation | Wheel or stick push, Rotate row for roll, the 3D mouse's right-drag tilt |

What carries over from WayVR as a pattern: "touch picks the mode, the trigger acts in it, the mode can't change mid-click, the laser shows the mode". What doesn't: the bindings file (Frametop isn't the input-focus app, and binding touch would take it from games), drawing every laser itself (SteamVR draws Frametop's), and grip as grab (grip is SteamVR's laser toggle here).

## 4. Hook points for touch modifiers

In the order a touch would travel:

1. **Read per-button touch.** `TouchTracker` and `ControllerWatch` in `input/game_pause.py` already get every `/input/<button>/touch` from `input/vrws.py`. Add per-button reporting and a gate of its own next to the touch feed, pause gesture and pad (the reader stops when none of them wants it, `input/game_pause.py:401-405`). The controllers' root paths can be `/devices/cv/<serial>` while the 3D mouse holds a hand role, which the reader already handles (`controllers()`, `Hearing`).
2. **Decide the modifier.** The relay (`input/input-relay.py`) owns key routing, taps, `release_keys` and "where typing goes". A mapping such as `controller_touch: {"right/a": "alt", ...}` next to `controller_buttons` in `~/.config/frametop-input.json`, set from Frametop Settings' Controllers page (`input-settings/`, `conf/ft_input_actions.py`), would fit how mappings work now. **Inferred**: the names here are suggestions.
3. **Send it.** Either as held keys on ft-screens' seat (the path the relay's keys take now, which updates `g_alt`/`g_ctrl`/`g_shift` through `ft_vr_key`), or as a "touch modifier" message that ft-screens applies only around a hand controller's click (`screens/vr.cpp:6957-6990`, where `e.controller = IsHandController(...)` is known). Only for the desktop. When typing goes to Steam the touch should do nothing, or Steam's UI would get modifiers.
4. **Make it come up.** `held-keys.h`, the relay's `release_keys`, and pause, desktop restart and relay restart paths. Check against `docs/charts/G3-input-Keys.tla` (`Mods`).
5. **Show it.** One of options A to C above, in ft-screens, keyed by the touching hand's device (`IsHandController`, controller role) and the panel its tip ray is on.
6. **Prove it.** The testbench can press `--touch on` on `a`, `b`, `x`, `y` (`testbench/docs/controller-inputs.md`), and the `verify-frametop` skill drives the live Frametop with nobody wearing the headset. A key-state readback (`keys` on `@ft_screens`, docs/reference.md) shows whether Alt went down and came up.

## 5. Free inputs for a one-button move-all

Grip stays laser on/off, and the bar and its menu stay. Candidates, with what each costs:

| Input | Free? | Notes |
| --- | --- | --- |
| **Touch the fourth face button, then trigger on any panel** | Yes, once three buttons are Alt, Ctrl, Shift | Closest to WayVR (point at any screen and hold). The touch shows the move-all colour (carry-all's fuchsia would match its border), and the trigger press on a panel's content calls `LayoutGrabStart` with that controller instead of clicking into the panel, like `ModCarry` does for Alt+click. Release ends it through the bar's catcher. Takes nothing from games (web socket read). |
| A mapped button press (any of the 18, say right `x` or a thumbstick click) | Yes, nothing mapped by default | Needs a new relay action and a held start: `vrbtn` press starts the move on the panel this hand's tip ray is on, `vrbtn` release ends it (the bar catcher listens for laser mouse-ups, not `vrbtn`). Takes the button from SteamVR's overlay input, and from games with In games on. A Steam-visible press may drop laser mode for about 40 ms (docs/gaze-controllers.md), and a held move needs the laser. Untested. |
| Long press of the trigger on a panel's content | Partly | A long trigger hold on content is already a drag or text selection in KDE (`docs/controller-click-stability.md`). Clashes. |
| Long press on the bar | No | Already moves one panel (500 ms). |
| A chord (both triggers, trigger + bumper) | Mostly | Both-hand chords are awkward with one controller and resemble the two-hand resize gestures. Untested. |
| Touch-modified grip (touch a face button and squeeze grip) | Unclear | Grip is SteamVR's laser toggle. A squeeze would still toggle the laser. Avoid. |
| A bar button (a "move all" pill beside the bar) | Yes | One aimed click, no new controller input. Still two steps away from "any screen, one button" and against the pooled-controls design (docs/design-controls.md keeps the bar to the bar and the corner). |

How the move behaves needs no new design: `layoutgrab.h` already keeps the set level, turns it about you as the held point goes round, raises and lowers it and brings it nearer, and ends on release. WayVR's set follows the hand rigidly only with B touched. Frametop's never tilts. That difference is for #8.

## Open questions for the grilling tickets

- #7: hold on touch (real held keys, tap suppression) or modifier only around a click.
- #7: which colour method (A, B or C), and the palette. WayVR's was teal, orange, purple and red.
- #7: whether touch modifiers work when typing goes to Steam or a remote display (the relay's routing decides).
- #8: the fourth button's touch plus trigger, or a pressed button. If touch: what the trigger on a bar or a resize band does while the fourth button is touched.
- Both: Steam's own reading of the controllers. Unknown whether a touch alone changes Steam's or SteamVR's laser mode. Worth one testbench run before the spec.
