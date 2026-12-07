---------------------------- MODULE G3Keys ----------------------------
(* G3 "held keys come up where they went down" (the DEE-222 class), read from Frametop at 78e93b1,
   with the K1-K7 fixes (DEE-263..269) since. Line numbers are 78e93b1's.
   One key or button on one device, followed from the hand to every place that can hold it down:
     seat       ft-screens' own keyboard state (key_held), which routes a release  compositor.c 817-845
     kwin       KWin, ft-screens' client, has it down                             compositor.c 826-861
     lost       a release ft-screens owes KWin until a surface has focus      screens/held-keys.h, compositor.c 825-861
     remote     a remote display's keyboard (ft_remote_key)                   compositor.c 966-969, 533-537
     frunner    Frunner's search (spot_send)                                  compositor.c 959-964
     vdev       the relay's virtual keyboard or mouse (uinput, kept in the
                systemd fd store across relay restarts)                       input/input-relay.py 473-505
     drv        the pointer driver's button (via the helper, "btn trigger")   input-relay.py 867-893
   Kind:
     "key"    a local pass-through keyboard, a key that isn't a modifier   input-relay.py 2163-2176, 1726-1758
     "mod"    the same, a modifier (a new relay lets go of those at start) input-relay.py 2042-2050
     "host"   a host's keyboard over the network (remote displays' input) input-relay.py 2171-2176
     "button" a pointer-role mouse button (left)                          input-relay.py 2178-2194
     "touch"  a touch modifier: the right controller's A, B or X touched (#27; input/touchmods.py,
              screens/touchmods.h). phys is the touch, past its debounce. The relay holds the key
              while the target ft-screens last said (heard) is a panel and nothing's paused, and
              names that target with the press; ft-screens puts it there, or where the touch keys
              down already are (led), and its release where the press went. A change of target is
              the relay letting go and pressing again. The laser moves any time (laser), and the
              relay hears of it later (Hear).
   Restarts: the relay may die and come back (systemd restarts it). Toggles: pause and POINTER=0/1. *)
EXTENDS Naturals

CONSTANTS Kind, Restarts, Toggles

VARIABLES
  phys,        \* the key is physically down
  relayUp,     \* input-relay.py runs
  grabbed,     \* the relay holds the device's grab (EVIOCGRAB): only it sees the key
  typing,      \* typing goes to the desktop (desktop_until; ft-screens' keys_desktop)
  screensDown, \* the relay told ft-screens the key went down (screens_down)
  seat, kwin, lost, \* ft-screens' keyboard has it down, KWin has it down, ft-screens owes KWin its release
  focus,       \* a desktop surface has keyboard focus
  remote, remoteHeld,   \* a remote display has the typing (key_remote), and has the key down
  frunner, frunnerHeld, \* Frunner is open, and has the key down
  vdev, nodeHeld,       \* the virtual device has it down, the relay's node.held says so
  drv, drvDown,         \* the driver button is down, the relay's Pointer.driver_down says so
  paused, pointerOn,    \* Frametop is paused, POINTER=1 (pointer_conf)
  \* "touch" only (screensDown is then the relay's touchmods.down: it sent the press). The targets are
  \* "none", "desktop" and "remote"; remoteHeld is then the remote screen the touch key went to.
  laser,       \* the right laser's target, as ft-screens sees it now (touch_target)
  heard,       \* ...as the relay last heard it (the "keyboard" message's seventh word)
  relOn,       \* the target the relay sent the press to (touchmods.down_on)
  led          \* where ft-screens put it (struct ft_touch_keys' on)

TVars == <<laser, heard, relOn, led>>
vars == <<phys, relayUp, grabbed, typing, screensDown, seat, kwin, lost, focus, remote, remoteHeld,
          frunner, frunnerHeld, vdev, nodeHeld, drv, drvDown, paused, pointerOn, laser, heard, relOn, led>>
Targets == {"none", "desktop", "remote"}

Keyboard == Kind \in {"key", "mod", "host"}
Seat == Keyboard \/ Kind = "touch"  \* reaches ft-screens' seat
\* the relay reads the device: a pass-through keyboard only while grabbed (else Steam reads it raw)
Reaches == relayUp /\ (Kind \in {"key", "mod"} => grabbed)
Active == pointerOn /\ ~paused  \* state["pointer"]

TypeOK == /\ \A v \in {phys, relayUp, grabbed, typing, screensDown, seat, kwin, lost, focus, remote, remoteHeld,
                       frunner, frunnerHeld, vdev, nodeHeld, drv, drvDown, paused, pointerOn} : v \in BOOLEAN
          /\ \A t \in {laser, heard, relOn, led} : t \in Targets

Init == /\ phys = FALSE /\ relayUp = TRUE /\ typing \in BOOLEAN /\ focus \in BOOLEAN
        /\ grabbed = (IF Kind \in {"key", "mod"} THEN typing ELSE Kind = "button")
        /\ screensDown = FALSE /\ seat = FALSE /\ kwin = FALSE /\ lost = FALSE
        /\ remote = FALSE /\ remoteHeld = FALSE /\ frunner = FALSE /\ frunnerHeld = FALSE
        /\ vdev = FALSE /\ nodeHeld = FALSE /\ drv = FALSE /\ drvDown = FALSE
        /\ paused = FALSE /\ pointerOn \in (IF Kind = "button" THEN BOOLEAN ELSE {FALSE})
        /\ laser \in (IF Kind = "touch" THEN Targets ELSE {"none"})
        /\ heard = "none" /\ relOn = "none" /\ led = "none"

\* ft-screens' handle_key for a press: Frunner, else the remote, else the desktop if it types there
\* and a screen has focus ("ok typing goes to Steam", "ok no focus"); send_key ignores a second press
ScreensPress ==
  IF frunner THEN /\ frunnerHeld' = TRUE /\ UNCHANGED <<seat, kwin, remoteHeld>>
  ELSE IF remote THEN /\ remoteHeld' = TRUE /\ UNCHANGED <<seat, kwin, frunnerHeld>>
  ELSE IF focus /\ typing THEN /\ seat' = TRUE /\ kwin' = TRUE /\ UNCHANGED <<remoteHeld, frunnerHeld>>
  ELSE UNCHANGED <<seat, kwin, remoteHeld, frunnerHeld>>
\* and a release: the desktop's own key (key_held) always goes to the desktop; send_key lets go of
\* it on the seat, and with no screen focused KWin gets it with the next focus (ft_lost_keys_add)
ScreensRelease ==
  IF frunner /\ ~seat THEN /\ frunnerHeld' = FALSE /\ UNCHANGED <<seat, kwin, lost, remoteHeld>>
  ELSE IF remote /\ ~seat THEN /\ remoteHeld' = FALSE /\ UNCHANGED <<seat, kwin, lost, frunnerHeld>>
  ELSE IF seat /\ focus THEN /\ seat' = FALSE /\ kwin' = FALSE /\ UNCHANGED <<lost, remoteHeld, frunnerHeld>>
  ELSE IF seat THEN /\ seat' = FALSE /\ lost' = TRUE /\ UNCHANGED <<kwin, remoteHeld, frunnerHeld>>
  ELSE UNCHANGED <<seat, kwin, lost, remoteHeld, frunnerHeld>>
ScreensSame == UNCHANGED <<seat, kwin, lost, remoteHeld, frunnerHeld>>

Press ==
  /\ ~phys /\ phys' = TRUE
  /\ IF ~Reaches \/ Kind = "touch" THEN UNCHANGED <<screensDown, seat, kwin, lost, remoteHeld, frunnerHeld, vdev, nodeHeld, drv, drvDown>>
     ELSE IF Keyboard THEN
       /\ screensDown' = TRUE /\ ScreensPress /\ UNCHANGED <<lost, drv, drvDown>>
       \* a host's key also goes to Steam, by the virtual keyboard, while typing doesn't go to the desktop
       /\ IF Kind = "host" /\ ~typing THEN vdev' = TRUE /\ nodeHeld' = TRUE ELSE UNCHANGED <<vdev, nodeHeld>>
     ELSE IF Active THEN  \* pointer mode: the helper's "btn trigger 1"
       /\ drv' = TRUE /\ drvDown' = TRUE /\ UNCHANGED <<screensDown, vdev, nodeHeld>> /\ ScreensSame
     ELSE  \* paused or POINTER=0: the virtual mouse
       /\ vdev' = TRUE /\ nodeHeld' = TRUE /\ UNCHANGED <<screensDown, drv, drvDown>> /\ ScreensSame
  /\ UNCHANGED <<relayUp, grabbed, typing, focus, remote, frunner, paused, pointerOn>>

Release ==
  /\ phys /\ phys' = FALSE
  /\ IF ~Reaches \/ Kind = "touch" THEN UNCHANGED <<screensDown, seat, kwin, lost, remoteHeld, frunnerHeld, vdev, nodeHeld, drv, drvDown>>
     ELSE IF Keyboard THEN
       /\ screensDown' = FALSE /\ ScreensRelease /\ UNCHANGED <<drv, drvDown>>
       /\ IF Kind = "host" /\ nodeHeld THEN vdev' = FALSE /\ nodeHeld' = FALSE ELSE UNCHANGED <<vdev, nodeHeld>>
     ELSE IF nodeHeld THEN  \* it went down on the virtual mouse: it comes up there (went_virtual, K1)
       /\ vdev' = FALSE /\ nodeHeld' = FALSE /\ UNCHANGED <<screensDown, drv, drvDown>> /\ ScreensSame
     ELSE IF Active THEN  \* do_action(.., 0): "btn trigger 0", and the relay's loop goes on (continue)
       /\ drv' = FALSE /\ drvDown' = FALSE /\ UNCHANGED <<screensDown, vdev, nodeHeld>> /\ ScreensSame
     ELSE
       /\ vdev' = FALSE /\ nodeHeld' = FALSE /\ UNCHANGED <<screensDown, drv, drvDown>> /\ ScreensSame
  /\ UNCHANGED <<relayUp, grabbed, typing, focus, remote, frunner, paused, pointerOn>>

\* reconcile_desktop_keys, every second: a key the desktop has down that no device holds comes up
Reconcile ==
  /\ relayUp /\ Keyboard /\ screensDown /\ ~phys
  /\ screensDown' = FALSE /\ ScreensRelease
  /\ UNCHANGED <<phys, relayUp, grabbed, typing, focus, remote, frunner, vdev, nodeHeld, drv, drvDown, paused, pointerOn>>

\* typing moves between the desktop and Steam (a click, a panel, a pause); the grab follows in ApplyRoles
TypingFlip ==
  /\ Keyboard /\ typing' = ~typing
  /\ UNCHANGED <<phys, relayUp, grabbed, screensDown, seat, kwin, lost, focus, remote, remoteHeld, frunner, frunnerHeld,
                 vdev, nodeHeld, drv, drvDown, paused, pointerOn>>
\* apply_roles: a pass-through keyboard's grab waits for its keys to come up
ApplyRoles ==
  /\ relayUp /\ Kind \in {"key", "mod"} /\ grabbed # typing /\ ~phys
  /\ grabbed' = typing
  /\ UNCHANGED <<phys, relayUp, typing, screensDown, seat, kwin, lost, focus, remote, remoteHeld, frunner, frunnerHeld,
                 vdev, nodeHeld, drv, drvDown, paused, pointerOn>>

FocusLeave ==
  /\ Seat /\ focus /\ focus' = FALSE
  /\ UNCHANGED <<phys, relayUp, grabbed, typing, screensDown, seat, kwin, lost, remote, remoteHeld, frunner, frunnerHeld,
                 vdev, nodeHeld, drv, drvDown, paused, pointerOn>>
\* keyboard_enter sends the releases owed (ft_lost_keys_take), but of a key down again, and then the
\* modifiers held: a touch modifier pressed with no screen focused reaches KWin now
FocusEnter ==
  /\ Seat /\ ~focus /\ focus' = TRUE
  /\ IF Kind = "touch" THEN kwin' = seat /\ lost' = FALSE
     ELSE IF lost THEN kwin' = FALSE /\ lost' = FALSE ELSE UNCHANGED <<kwin, lost>>  \* (seat is up: no press without focus)
  /\ UNCHANGED <<phys, relayUp, grabbed, typing, screensDown, seat, remote, remoteHeld, frunner, frunnerHeld,
                 vdev, nodeHeld, drv, drvDown, paused, pointerOn>>
\* a click on a remote display: it takes the typing, Frunner goes (spot_dismiss)
RemoteOn ==
  /\ Keyboard /\ ~remote /\ remote' = TRUE /\ frunner' = FALSE /\ frunnerHeld' = FALSE
  /\ UNCHANGED <<phys, relayUp, grabbed, typing, screensDown, seat, kwin, lost, focus, remoteHeld, vdev, nodeHeld,
                 drv, drvDown, paused, pointerOn>>
\* a click elsewhere: set_key_remote(-1) blurs it, and ft_remote_blur lets go of its keys
RemoteOff ==
  /\ Keyboard /\ remote /\ remote' = FALSE /\ remoteHeld' = FALSE
  /\ UNCHANGED <<phys, relayUp, grabbed, typing, screensDown, seat, kwin, lost, focus, frunner, frunnerHeld,
                 vdev, nodeHeld, drv, drvDown, paused, pointerOn>>
\* Frunner opens (it blurs the remote) and closes (its window, and what it held, go)
FrunnerOpen ==
  /\ Keyboard /\ ~frunner /\ frunner' = TRUE /\ remote' = FALSE /\ remoteHeld' = FALSE
  /\ UNCHANGED <<phys, relayUp, grabbed, typing, screensDown, seat, kwin, lost, focus, frunnerHeld,
                 vdev, nodeHeld, drv, drvDown, paused, pointerOn>>
FrunnerClose ==
  /\ Keyboard /\ frunner /\ frunner' = FALSE /\ frunnerHeld' = FALSE
  /\ UNCHANGED <<phys, relayUp, grabbed, typing, screensDown, seat, kwin, lost, focus, remote, remoteHeld,
                 vdev, nodeHeld, drv, drvDown, paused, pointerOn>>

\* pause_changed: on pause, stand_down lets go of the driver buttons and the pointer goes (None)
Pause ==
  /\ Toggles /\ Kind \in {"button", "touch"} /\ ~paused /\ paused' = TRUE
  /\ IF pointerOn THEN drv' = FALSE /\ drvDown' = FALSE ELSE UNCHANGED <<drv, drvDown>>
  /\ UNCHANGED <<phys, relayUp, grabbed, typing, screensDown, seat, kwin, lost, focus, remote, remoteHeld, frunner,
                 frunnerHeld, vdev, nodeHeld, pointerOn>>
Resume ==
  /\ Toggles /\ Kind \in {"button", "touch"} /\ paused /\ paused' = FALSE
  /\ UNCHANGED <<phys, relayUp, grabbed, typing, screensDown, seat, kwin, lost, focus, remote, remoteHeld, frunner,
                 frunnerHeld, vdev, nodeHeld, drv, drvDown, pointerOn>>
\* load_config with POINTER=0 stands the pointer down (K2: its driver buttons come up) and drops
\* pointer_conf; POINTER=1 makes a new Pointer
PointerOff ==
  /\ Toggles /\ Kind = "button" /\ pointerOn /\ pointerOn' = FALSE
  /\ drv' = FALSE /\ drvDown' = FALSE
  /\ UNCHANGED <<phys, relayUp, grabbed, typing, screensDown, seat, kwin, lost, focus, remote, remoteHeld, frunner,
                 frunnerHeld, vdev, nodeHeld, paused>>
PointerOn ==
  /\ Toggles /\ Kind = "button" /\ ~pointerOn /\ pointerOn' = TRUE /\ drvDown' = FALSE
  /\ UNCHANGED <<phys, relayUp, grabbed, typing, screensDown, seat, kwin, lost, focus, remote, remoteHeld, frunner,
                 frunnerHeld, vdev, nodeHeld, drv, paused>>

\* the relay dies: its grabs go with it and it forgets screens_down, node.held and driver_down.
\* ft-screens (a datagram socket) never hears; the uinput devices stay in the fd store.
RelayDies ==
  /\ Restarts /\ relayUp /\ relayUp' = FALSE /\ grabbed' = FALSE
  /\ screensDown' = FALSE /\ nodeHeld' = FALSE /\ drvDown' = FALSE
  /\ UNCHANGED <<phys, typing, seat, kwin, lost, focus, remote, remoteHeld, frunner, frunnerHeld, vdev, drv, paused, pointerOn>>
\* ft-screens' "keys release" (release_all_keys): Frunner lets go of its keys ("keys release" there),
\* the remote is blurred, the seat's keys come up (in KWin, or owed with no focus), and with a focus
\* the keyboard enters again, which hands KWin what was owed
ScreensLetGo ==
  /\ seat' = FALSE /\ remoteHeld' = FALSE /\ frunnerHeld' = FALSE
  /\ IF focus THEN kwin' = FALSE /\ lost' = FALSE ELSE kwin' = kwin /\ lost' = (lost \/ seat)
\* a new relay: modifiers and mouse buttons come up on the desktop, then every key there ("keys
\* release", K3); its virtual keyboard and mouse, reused from the fd store, let go of every key (K6),
\* and the helper of every driver button (K7: "btn trigger 0" and the rest, which a helper with the
\* mouse's button down passes on). A pointer device is grabbed at once; a pass-through keyboard
\* waits for ApplyRoles.
RelayStarts ==
  /\ Restarts /\ ~relayUp /\ relayUp' = TRUE
  /\ grabbed' = (Kind = "button")
  /\ ScreensLetGo
  /\ vdev' = FALSE /\ drv' = FALSE
  /\ UNCHANGED <<phys, typing, screensDown, focus, remote, frunner, nodeHeld, drvDown, paused, pointerOn>>

\* Touch modifiers. ft-screens' touch_key: a press goes where the touch keys down already are, else to
\* the target the relay names; a release goes where its press went (ft_touch_keys).
TouchPress(to) ==
  LET at == IF led # "none" THEN led ELSE to IN
  /\ led' = at
  /\ IF at = "desktop" THEN seat' = TRUE /\ kwin' = (kwin \/ focus) /\ UNCHANGED <<lost, remoteHeld>>
     ELSE IF at = "remote" THEN remoteHeld' = TRUE /\ UNCHANGED <<seat, kwin, lost>>
     ELSE UNCHANGED <<seat, kwin, lost, remoteHeld>>
TouchRelease ==
  /\ led' = "none"
  /\ IF led = "desktop" /\ focus THEN seat' = FALSE /\ kwin' = FALSE /\ UNCHANGED <<lost, remoteHeld>>
     ELSE IF led = "desktop" THEN seat' = FALSE /\ lost' = TRUE /\ UNCHANGED <<kwin, remoteHeld>>
     ELSE IF led = "remote" THEN remoteHeld' = FALSE /\ UNCHANGED <<seat, kwin, lost>>
     ELSE UNCHANGED <<seat, kwin, lost, remoteHeld>>
TouchSame == UNCHANGED <<phys, relayUp, grabbed, typing, focus, remote, frunner, frunnerHeld, vdev, nodeHeld, drv,
                         drvDown, paused, pointerOn>>
\* the laser goes onto a panel, another, or off them (or ft-screens pauses, hides, a gamepad mode)
LaserMoves ==
  /\ Kind = "touch" /\ laser' \in Targets \ {laser}
  /\ UNCHANGED <<heard, relOn, led, screensDown, seat, kwin, lost, remoteHeld>> /\ TouchSame
\* keys_update says where they go, on a change (and every second)
Hear ==
  /\ Kind = "touch" /\ relayUp /\ heard # laser /\ heard' = laser
  /\ UNCHANGED <<laser, relOn, led, screensDown, seat, kwin, lost, remoteHeld>> /\ TouchSame
\* touchmods.update: held while touched, with a target and nothing paused; let go, on the target it
\* went down on, when not, or the target changes (then held again: RelayHold)
Want == phys /\ heard # "none" /\ ~paused
RelayHold ==
  /\ Kind = "touch" /\ relayUp /\ ~screensDown /\ Want
  /\ screensDown' = TRUE /\ relOn' = heard /\ TouchPress(heard)
  /\ UNCHANGED <<laser, heard>> /\ TouchSame
RelayLetGo ==
  /\ Kind = "touch" /\ relayUp /\ screensDown /\ (~Want \/ heard # relOn)
  /\ screensDown' = FALSE /\ TouchRelease
  /\ UNCHANGED <<laser, heard, relOn>> /\ TouchSame

Next == \/ /\ \/ Press \/ Release \/ Reconcile \/ TypingFlip \/ ApplyRoles \/ FocusLeave \/ FocusEnter \/ RemoteOn
              \/ RemoteOff \/ FrunnerOpen \/ FrunnerClose \/ Pause \/ Resume \/ PointerOff \/ PointerOn
              \/ RelayDies
           /\ UNCHANGED TVars
        \* a new relay has heard nothing yet, and ft-screens' "keys release" let go of the touch keys too
        \/ RelayStarts /\ heard' = "none" /\ led' = "none" /\ UNCHANGED <<laser, relOn>>
        \/ LaserMoves \/ Hear \/ RelayHold \/ RelayLetGo

Spec == Init /\ [][Next]_vars

\* The key is up, the relay runs and has nothing left to reconcile: then nothing has it down,
\* save a release ft-screens owes KWin until it has focus again (DEE-222).
Settled == ~phys /\ relayUp /\ ~screensDown
DesktopComesUp == Settled => (~seat /\ (~kwin \/ lost) /\ ~remoteHeld /\ ~frunnerHeld)
VirtualComesUp == Settled => ~vdev
DriverComesUp  == Settled => ~drv
\* A touch key is down only where ft-screens noted it went (so its release goes there), on one target.
TouchWhereItWentDown == Kind = "touch" => ((seat => led = "desktop") /\ (remoteHeld => led = "remote"))
\* With the relay caught up (it heard where the laser is, and has nothing left to do), the touch key is
\* down exactly while touched on a panel with nothing paused, and on the panel the laser is on.
TouchFollowsLaser ==
  (Kind = "touch" /\ relayUp /\ heard = laser /\ ~ENABLED RelayHold /\ ~ENABLED RelayLetGo) =>
    /\ (seat \/ remoteHeld) = (phys /\ laser # "none" /\ ~paused)
    /\ (seat => laser = "desktop")
    /\ (remoteHeld => laser = "remote")
=============================================================================
