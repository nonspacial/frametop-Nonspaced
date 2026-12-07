# G3 Input and pointer

The group's notes, from [the charts' README](README.md): what the chart and the model cover, their configs, and what's held by tests instead.


Covers the input relay (device roles, grabs, bindings, the typing target, the fd store), ft-screens' keys, the pointer helper's laser and its one trigger, the driver, Full Keyboard and ft-textinput, voice typing, and gamepad mode.

Models:

- `G3-input-Keys.tla` (module `G3Keys`): every key and button that goes down comes up on the target it went down on. Configs: `Buttons`, `ButtonsRestart`, `Host`, `Keys`, `Mods`, `Stay`, `Touch`.
- `G3-input-Laser.tla` (module `G3Laser`): one owner for each hand's laser, and one holder of the trigger. Configs: `Code`, and `Waits` (let-go waits for a touch to end).

Results at `78e93b1`:

| Model and config | Holds | Breaks |
| --- | --- | --- |
| Keys Buttons | TypeOK, DesktopComesUp (144 states) | VirtualComesUp (K1, 3 steps), DriverComesUp (K2, 3 steps) |
| Keys ButtonsRestart | TypeOK, DesktopComesUp (72) | VirtualComesUp (K6), DriverComesUp (K7) |
| Keys Host | TypeOK, DriverComesUp (550) | DesktopComesUp (K3), VirtualComesUp (K6) |
| Keys Keys | TypeOK, VirtualComesUp, DriverComesUp (300) | DesktopComesUp (K3, 4 steps) |
| Keys Mods | Every rule (180) | None |
| Keys Stay | Every rule (96) | None |
| Laser Code | TypeOK, OneOwnerPerHand (302) | OneTriggerHolder (K4, 3 steps), HolderHasTrigger (K4, 4 steps), NoOrphanTrigger (K5, 5 steps) |
| Laser Waits | TypeOK, OneOwnerPerHand, NoOrphanTrigger (178) | OneTriggerHolder, HolderHasTrigger (K4) |

The DEE-222 stuck-keys fix (`956ed81`) is drawn green.

Results with the fixes (`4606ad0`): every rule holds in every config, 34 runs. States per run: Keys 52 (Buttons) to 252 (Host); Laser 82 (Code) and 70 (Waits). The models now describe the fixed code. To see the old breaks, check out `f85dff9` and run its copy of the models. Undoing K4 and K5 in the Laser model, or K6 and K7 in the Keys model, brings the old counts and breaks back, so the rules aren't vacuous.

Touch modifiers (#27; `input/touchmods.py`, `screens/touchmods.h`) are the Keys model's `Touch` config: the relay says the debounced touch set to ft-screens (empty while paused or while it knows of a VR game), and ft-screens holds the modifier on the panel the right laser is on (the desktop or one of two remote displays) and lets go of it there when the laser leaves, a VR game runs (its own `g_gameRunning`), or the touch ends. A keyboard holds the same key where typing goes; a remote display typing leaves lets go of the keyboard's keys there but not the touch's (r1: "blur keep", which a Moonlight stream, a KWin window and a Together panel know), and of both on a Mac (r2), where the touch presses its own again; a laser's click reaches its panel only after ft-screens has put the touch where the laser is. Six rules of its own beside the four: `HeldWhileHeld` (the key is down on a target exactly while the touch or the keyboard holds it there), `TouchFollowsLaser`, `TouchComesUp`, `NoTouchInGame`, `ClickHasTouch` and `NoBareUp` (the touch's key comes up on its target only the touch's way). All ten hold (82,944 states, 2026-12-07). Which backend gets which blur is held by `screens/tests/touchmods-test.c` (`ft_touch_blur`), not the model. Each breaks with its fix undone: without the per-target holds, `HeldWhileHeld` (Hear -> TouchStep -> KbPress -> KbRelease, a keyboard's Shift tap dropping the touch's); with a click before the step, `ClickHasTouch` (Hear -> Click); without ft-screens' own game gate, `NoTouchInGame` (Hear -> TouchStep -> GameFlips); with a blur that lets go of the touch's key, `NoBareUp` and `HeldWhileHeld` (Hear -> TouchStep -> TypingMoves). An earlier version, where the relay made the keys from what ft-screens last said, broke `TouchFollowsLaser` on a laser that moved twice before the relay heard: the decision is ft-screens' now.

Move-all on right Y's touch (#29; `screens/touchmods.h`'s `ft_touch_press`, `TouchMoveAll` in `screens/vr.cpp`) adds `carrying` to the `Touch` config: while Move All Windows carries (started by either controller's trigger on a panel with Y touched, or by the bar menu's row), the touch holds nothing, so what it held comes up on the target it went down on and goes down again after (`CarryFlips`, and `~carrying` in `Wanted`). The trigger's press and release never reach the app, which the model doesn't draw (no button here): `screens/tests/touchmods-test.c` holds that: the press's release is used up wherever it lands, a reset ending the carry with the trigger held included, and the same hand's next trigger press anywhere ends that claim, so it can't swallow a later drag's release (`ft_touch_trigger_down`, `ft_touch_release`, run first by `PollOverlay` for every laser event on our overlays). A seventh rule, `NoTouchInCarry`: with ft-screens' step done, nothing is held by the touch during a carry. All eleven hold (61,528 to 89,443 states a rule, 2026-12-07). Without `~carrying` in `Wanted`, `NoTouchInCarry` breaks (Hear -> TouchStep -> CarryFlips).

The touch modifiers' first council round (2026-12-07) widened the `Touch` config where its fixes touch these rules. Typing may move with the keyboard's key held (the remote display it leaves lets go of the keyboard's key there), and that key may be Right Shift, another key on the same host than the touch's Left Shift. `mask` is the Shift bit a Moonlight stream (r1) sends with every key (`stream/streamkeys.h`, set from either side's key held); `clipAt` is where the desktop's clipboard went (typing's press and focus send it, a blur brings it back; a touch's key, marked `key C V touch`, doesn't). `StreamRestarts` is a remote display's stream ending and starting again, or a new display taking its index: nothing of ours is down on its host after, and ft-screens forgets what it held there, the touch pressing its own again (`ft_screens_remote_reset`, as the stream ends and as the new one goes live). `PopupMove` is the laser going onto a panel's popup and back onto its window, the window's enter and the popup's leave in one poll; `aim` is where the laser really is, `laser` what ft-screens makes of it (by the overlay it's on, `ft_touch_aim`), and `TouchFollowsLaser` now asks for `aim`. Two rules of their own: `ShiftBitTrue` (r1's Shift bit is on exactly while a Shift, either side's, is down there) and `ClipWithTyping` (only the display typing goes to has the clipboard). All thirteen hold (935,424 states, one run of every rule, 2026-12-07). Each fix undone, as the model's Undo comments say, breaks a rule: a touch's key taking the clipboard, `ClipWithTyping` (Press -> Hear -> TouchStep); the holds kept through a restart, `HeldWhileHeld` (KbPress -> StreamRestarts); the touch's key kept through it, `HeldWhileHeld` (Press -> Hear -> TouchStep -> StreamRestarts); the Shift bit of the key that changed last, `ShiftBitTrue` (Press -> Hear -> TouchStep -> KbPress -> KbRelease, the keyboard's Right Shift let go under the touch's Left); a popup's leave clearing its panel, `TouchFollowsLaser` (Press -> Hear -> PopupMove -> PopupMove). The other Keys configs hold as before. The rest of the round is outside these rules and is held by tests: the trigger used up on our content that can't carry (`ft_touch_press`), no F24 where a carry took Alt, the gate by the panel's own showing (`screens/tests/touchmods-test.c`); the reader's touches of a disconnected controller, a held button's chatter and the face buttons skipped while paused (`input/test/touch-test.py`, `input/test/reader-test.py`, `input/test/pause-test.py`); `blur keep` in a KWin window's and a Together panel's backends (`stream/test/streamkeys-test.cpp`, `together/tests/panelhand-test.cpp`).

The Laser model's `Waits` config (let-go paths wait for a touch) was the other way to fix K5. The fix took the code's way instead: the touch goes, with its trigger up. Both configs hold.

The chart (`G3-input.mmd`, `.svg`) still draws K1 to K7 red. It is due a redraw.

Gamepad mode has moved on since the chart, and the models don't draw it (2026-11-27; [docs/reference.md](../reference.md), "Gamepad mode works for Frametop panels too"):

- It is Frametop's own, not SteamVR's. The pill sits above a gamescope app's panel whenever typing goes to it, with no Steam menu needed. ft-screens takes its lasers off every panel while the mode lasts.
- There is a third target beside the chart's g1 and g2: a gamescope app's panel (`gamepad game [app id]`), with a pad of its own under the ids of Steam's virtual gamepad. For a Steam game that ships a Steam Input action list, the left stick presses the d-pad too (`input/steamactions.py`, `StickDpad` in `input/vrpad.py`).
- The ways out the chart doesn't have: both grips squeezed for 0.3 s (`vrgrips` from the controller reader), and the mouse waking the pointer.
- The controller reader asks vrserver again for a controller that is connected and silent (`vrws.Hearing` in `input/vrws.py`). Tests hold these: `input/test/control-test.py`, `input/test/stickdpad-test.py` and `input/test/reader-test.py`.

The relay's typing has a third target the models don't draw: Native Desktop while it has gamescope's focus (`typing_target`, `GamescopeFocus` in `input/input-relay.py`). Full Keyboard's keys and text come through the relay then, but go on the virtual keyboard like Steam's, and a held key still comes up where it went down (`kb_held`), so the Keys model's two sides cover it.

Fixed bugs:

| Id | Ticket | Rule | What happened | Fix |
| --- | --- | --- | --- | --- |
| K1 | DEE-263 | VirtualComesUp | A mouse button pressed while paused or with POINTER=0 went to the virtual mouse. A resume or POINTER=1 while it was held sent its release to the helper, and the virtual mouse kept it down | Fixed in `4606ad0`. The release of a button in `node.held` goes to the virtual device it went down on, whatever pointer mode or the binding says now |
| K2 | DEE-264 | DriverComesUp (minor) | POINTER=0 while a pointer-mode button was held dropped the Pointer with no stand_down, and the laser's trigger stayed down | Fixed in `4606ad0`. `load_config` stands the old pointer down (its driver buttons come up, then `hide pause`) |
| K3 | DEE-265 | DesktopComesUp | A relay restart while a key was down on the desktop. The new relay let go of modifiers and mouse buttons only, so KWin kept the key down and repeated it | Fixed in `4606ad0`. A relay that starts sends ft-screens `keys release`. ft-screens passes it on to Frunner, which lets go of its keys and stops a repeat |
| K4 | DEE-266 | OneTriggerHolder, HolderHasTrigger | The mouse's button asked nobody. Pressed during a touch or a ray pinch, it shared the one trigger and leftHeld, and the first let-go ended both drags | Fixed in `4606ad0`. The helper's mouse press ends a touch (trigger up first if down) and a ray pinch (released, no click), then presses |
| K5 | DEE-267 | NoOrphanTrigger | The pointer was let go while a touch held the trigger. The touch was forgotten with no trigger up, and the next wake connected the controller pressed | Fixed in `4606ad0`. The touch goes with `btn trigger 0` when it held the trigger |
| K6 | DEE-268 | VirtualComesUp | The virtual devices came back from the fd store with keys down after a relay restart, and the new relay's `node.held` was empty | Fixed in `4606ad0`. A reused virtual keyboard and mouse release every key at start (the kernel drops releases of keys that aren't down). A reused gamepad releases its buttons and centres its sticks |
| K7 | DEE-269 | DriverComesUp | A relay restart while a pointer-mode button was down. The release never reached the helper, and leftHeld and the driver's trigger stayed down until the next click | Fixed in `4606ad0`. A relay that starts sends the helper a release for every driver button. The helper ignores a release for a mouse button it doesn't have down, so a touch or ray hold keeps the trigger |

Design choices in these fixes (Daenon can override each):

- K3: a relay that starts releases every key (a full `keys release`), not only modifiers and mouse buttons. A key held through a relay restart comes up and has to be pressed again.
- K4: a mouse press ends any touch on a SteamVR panel, hovering or pressed, and any ray pinch, then takes the trigger. The touch comes back with ft-screens' next word after the mouse lets go.
- K2: POINTER=0 also hides the pointer (`hide pause`), so the virtual controller gives the laser back at once.
