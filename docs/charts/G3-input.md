# G3 Input and pointer

The group's notes, from [the charts' README](README.md): what the chart and the model cover, their configs, and what's held by tests instead.


Covers the input relay (device roles, grabs, bindings, the typing target, the fd store), ft-screens' keys, the pointer helper's laser and its one trigger, the driver, Full Keyboard and ft-textinput, voice typing, and gamepad mode.

Models:

- `G3-input-Keys.tla` (module `G3Keys`): every key and button that goes down comes up on the target it went down on. Configs: `Buttons`, `ButtonsRestart`, `Host`, `Keys`, `Mods`, `Stay`, and `Touch`, the touch modifiers ([below](#touch-modifiers-in-the-keys-model)).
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

## Touch modifiers in the Keys model

Touch modifiers (#27; `input/touchmods.py`, `screens/touchmods.h`) and move-all on right Y's touch (#29) are the Keys model's `Touch` config. What it draws: the relay says the debounced touch set to ft-screens (empty while paused or while it knows of a VR game), and ft-screens holds the modifier on the panel the right laser is on (the desktop, r1, a Moonlight stream that knows `blur keep`, or r2, a Mac that doesn't) and lets go of it there when the laser leaves, a VR game runs (its own `g_gameRunning`), Move All Windows carries (`carrying`) or the touch ends. Three sources hold the key on a target (`struct ft_holds`): the touch, the keyboard (Left or Right Shift, where typing goes), and someone of a Together room given a remote display's host (`peer`, `pOn`: `FT_BY_PEER`, `ft_touch_peer_send`). The laser's real place (`aim`) is apart from ft-screens' idea of it (`laser`), with popups (`PopupMove`, `PopupGoes`). r1's stream ends and comes back in three steps (`StreamEnds`, `StreamInput`, `StreamLive`: Moonlight takes input before its first picture), r2's restart is one (`StreamRestarts`). r1's socket may fill (`stall`), and what ft-screens sends there waits in a queue of `Cap` places (3 here, `FT_REMOTE_QUEUE` in `screens/remote.c`) that keeps a place for the release of each press its host has down and for typing's blur. The relay may die and start again (`RelayDies`, `RelayStarts`). Each fix is a one-line flag or expression in the model, with its undo in a comment there.

The rules, and what holds each:

- A key is down on a target exactly while a source holds it there, so it comes up where it went down, one source's release leaves another's hold, and a host whose stream restarted has it down again exactly when ft-screens says so. Model: `HeldWhileHeld`.
- With the relay caught up and ft-screens' step done, the touch holds the key exactly while touched, not paused or spent, in no VR game and no carry, on the panel the laser really is on (a popup and its window are one panel; a popup that closes leaves the laser on nothing). A press r1's host turns away waits for room. Model: `TouchFollowsLaser`.
- Nothing touched, typed or held by someone else, and caught up: nothing is down anywhere. Model: `TouchComesUp`.
- In a VR game, and while Move All Windows carries, the touch holds nothing. Model: `NoTouchInGame`, `NoTouchInCarry`.
- A laser's click while touched reaches its panel only after the touch is there, and only with the key down on its host; a click that would go without it (its press turned away) goes nowhere. Model: `ClickHasTouch`; `compositor.c`'s `touch_short` in `screens/tests/touchmods-test.c` (`ft_touch_short`).
- The touch's key comes up on a `blur keep` host only the touch's way: typing leaving keeps it, and a new relay lets go of it with a lone Alt's guard first. Model: `NoBareUp`. Which backend gets which blur: `screens/tests/touchmods-test.c` (`ft_touch_blur`); `blur keep` in a KWin window's and a Together panel's backends: `stream/test/streamkeys-test.cpp`, `together/tests/panelhand-test.cpp`.
- A Moonlight host's Shift bit is on exactly while either side's Shift is down there. Model: `ShiftBitTrue`.
- Only the remote display typing goes to has the desktop's clipboard; a touch's key (`key C V touch`) and someone else's (`peerkey`) don't move it. Model: `ClipWithTyping`.
- r1's queue never promises more places than it has, and a press there with its socket free and nothing waiting is taken; a repeated "focus" keeps no place. Model: `RoomForReleases`, `FreeTakesPress`. Past the real queue's 64 places, input before live, a full socket, releases where pressed, owed buffers, a repeated focus, a guarded Alt, what took, and a guest's guard taking their Alt's places: `screens/tests/remote-test.c`.
- Someone of a Together room is a third holder of a key on a remote display: their press, their release, a `blur keep` dropping theirs, and a new relay's `keys release` letting go of theirs where typing isn't. Model: `HeldWhileHeld`, `TouchComesUp`; `screens/tests/touchmods-test.c` (`ft_touch_peer_send`, `ft_touch_release_all`).
- A guest's touch key goes as a touch's act to an owner that said it takes it (per link), and as a plain key to one of an earlier build; the owner gives their lone Alt the F24 guard, not where someone else holds a modifier; a guest's modifier the owner's desktop refused waits for their click's focus. Tests: `together/tests/panelhand-test.cpp`, `controlrules-test.cpp`, `control-test.cpp`, `test_roominput.py`, `screens/tests/peerinput-test.c`.
- A lone Alt gets the F24 guard and no other modifier does: not where its press was turned away, nor where a Meta its host's ft-stream holds back is the only other key (`ft_holds_went`); a guarded release as the desktop's focused screen closes; none where a carry took Alt; a touch's F24 reaches a Moonlight host as plain F24. Tests: `screens/tests/touchmods-test.c`, `stream/test/streamkeys-test.cpp`.
- The relay's datagrams to ft-screens keep their order: a touched button's cancel before its mapping, a mapping's keys waiting behind it, a key-down never sent twice, a key-down a full queue turned away lost with its key-up, and a send that says sent, no room or nobody. Tests: `input/test/keys-test.py`, `input/test/touch-test.py` (`touchmods.Keys`, `AfterTouch`).
- The relay's F24 guard goes as a pair: a full queue refuses both, leaving no lost release behind, and a down that's taken always has its up behind it, waiting for room in order. Test: `input/test/keys-test.py` ("a guard a full queue refused", "a guard with no room in the socket").
- The reader's touches: a disconnected controller's go with it, a held button's chatter doesn't re-arm it, the face buttons are skipped while paused. Tests: `input/test/touch-test.py`, `input/test/reader-test.py`, `input/test/pause-test.py`.
- A poll's laser events are taken in the order they happened across a panel's overlays. Test: `screens/tests/touchmods-test.c` (`ft_laser_order`, `ft_laser_at`).
- A hand's aim: a leave clears it only from the device that set it, or from no device; it goes when the laser moved past a pixel's worth with nothing from SteamVR for 250 ms (the grip turned the laser off), unless that controller holds a press, a drag or carry, a bar's waiting press, or Move All Windows. Test: `screens/tests/touchmods-test.c` (`ft_touch_aim_leaves`, `ft_touch_aim_gone`, `ft_touch_aim_held`).
- Move-all's trigger press and release never reach the app, on a panel that can't carry the rest too, and the claim ends with that hand's next press; Steam's tile is no touch target; the gate is each panel's own showing. Test: `screens/tests/touchmods-test.c` (`ft_touch_press`, `ft_touch_trigger_down`, `ft_touch_release`). Shift+Tab during the 3D mouse's carry: `screens/tests/carrytab-test.cpp`.
- A Frametop windows instance's window (`window:`) is classed with Moonlight's Meta-holding streams. Test: `screens/tests/touchmods-test.c` (`ft_touch_meta_waits`).

Results (2026-12-08, the `Touch` config with someone of a Together room as the third holder): all fifteen rules (`TypeOK`, `DesktopComesUp`, `VirtualComesUp`, `DriverComesUp`, `HeldWhileHeld`, `TouchFollowsLaser`, `TouchComesUp`, `NoTouchInGame`, `NoTouchInCarry`, `ClickHasTouch`, `NoBareUp`, `ShiftBitTrue`, `ClipWithTyping`, `RoomForReleases`, `FreeTakesPress`) hold in one run, 94,932,992 states, depth 33. The other Keys configs hold with the same counts as before: Buttons 52, ButtonsRestart 56, Host 252, Keys 180, Mods 180, Stay 96. The third holder found one break in the code as it was: a new relay's `keys release` cleared ft-screens' holds with the guest's key still down on a remote display typing isn't on (RelayDies -> PeerPress -> RelayStarts), so a touch's Shift pressed and let go there later let it go under them; `ft_touch_release_all` now lets go of their keys first.

Each fix undone (its Undo comment in the model) breaks a rule. "Next" in a path is a relay dying or starting.

| Undo | Breaks | Path |
| --- | --- | --- |
| `PeerHolds == FALSE` (their key outside the holds) | `HeldWhileHeld` | KbPress -> PeerPress -> KbRelease |
| `RelayPeer == FALSE` (a new relay clears their hold, key left down) | `HeldWhileHeld` | Next -> PeerPress -> Next |
| `Reserve == FALSE` (no place kept for each release) | `RoomForReleases` | KbPress -> Fill -> PeerPress |
| `Dropping == TRUE` (no queue for r1) | `ClipWithTyping` | Fill -> TypingMoves |
| `Refused == FALSE` (a press turned away counted held) | `HeldWhileHeld` | KbPress -> Fill -> PeerPress |
| `FocusOnce == FALSE` (each "focus" keeps a place) | `FreeTakesPress` | Refocus -> Refocus -> KbPress |
| `ForgetAtInput == FALSE` (forget at the picture, not at input) | `HeldWhileHeld` | StreamEnds -> KbPress -> StreamInput |
| `RelayBare` (a new relay's bulk release first) | `NoBareUp` | Next -> Hear -> Next -> TouchStep -> Next |
| `TouchClip` (a touch's key takes the clipboard) | `ClipWithTyping` | Next -> Hear -> TouchStep |
| `MaskStep` (the Shift bit of the key that changed last) | `ShiftBitTrue` | KbPress -> PeerPress -> KbRelease |
| `PopupMove` (a popup's leave clears its panel) | `TouchFollowsLaser` | Next -> Hear -> PopupMove -> PopupMove |
| `PopupGoes` (the panel kept by its index) | `TouchFollowsLaser` | Next -> Hear -> PopupMove -> TouchStep -> PopupGoes |
| `StreamRestarts` (the holds kept through a restart) | `HeldWhileHeld` | KbPress -> StreamRestarts |
| `Wanted` without `~carrying` | `TouchFollowsLaser` | Next -> Hear -> TouchStep -> CarryFlips |

Re-run with `docs/charts/G3-input-check.py Keys` (one run per rule), or one run of every rule with TLC on `G3-input-Keys-Touch.cfg` (about 16 minutes on 16 workers).
