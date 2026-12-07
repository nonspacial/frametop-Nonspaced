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
     "touch"  a touch modifier (#27; input/touchmods.py, screens/touchmods.h), Shift say, and the same
              key on a keyboard. phys is the touch, past its debounce; the relay says the touch set
              to ft-screens (seen), empty while paused, and ft-screens holds the key on the panel the
              right laser is on (the desktop or one of two remote displays) while it's seen, and lets
              go of it there when the laser goes elsewhere or the touch ends. The keyboard's Shift
              goes where typing goes. A key is down on a target while either holds it there
              (struct ft_holds). A remote display typing leaves lets go of the keys' keys there,
              not the touch's (r1: a Moonlight stream's "blur keep", or a KWin window's or a
              Together panel's releases of the other keys alone); a Mac (r2) lets go of every key,
              and the touch presses its own again. A VR game shuts the touch out in ft-screens itself
              (g_gameRunning), whatever a new relay thinks. A laser's click reaches its panel only
              after ft-screens has put the touch where the laser is (FT_TOUCH_SYNC).
              The seat's focus and its owed releases are left out here: the other kinds check them.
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
  \* "touch" only:
  seen,        \* ft-screens has the touch in the relay's touch set (ft_touch_heard)
  spent,       \* ...touched through a "keys release": it holds nothing until let go
  laser,       \* the right laser's target ("none", or one of Places)
  tOn,         \* where ft-screens holds the touch's key ("none": not held; struct ft_touch's on)
  kb,          \* the keyboard's Shift is physically down
  kbOn,        \* where the relay's keys put it ("none": nowhere, or let go)
  typingTo,    \* where typing goes (one of Places)
  down,        \* [Places -> BOOLEAN]: the key is down on that target (KWin, or that display's host)
  held,        \* [Places -> SUBSET Sources]: who holds it there (ft_holds)
  game,        \* a VR game runs (ft-screens' g_gameRunning)
  relGame,     \* ...as the relay knows it (its pause.game: a new relay doesn't yet)
  clicked,     \* the last laser click while touched on a panel: "none", "with" or "without" the key down there
  bareUp,      \* the touch's key came up on its target some other way than the touch's (a bare Alt-up)
  carrying     \* Move All Windows carries the room (Y's touch and a trigger, or the bar menu's row, #29)

Places == {"desktop", "r1", "r2"}
Keeps == {"r1"}   \* the remote displays that keep a touch's keys as typing leaves (ft_touch_blur)
Sources == {"keys", "touch"}
TVars == <<seen, spent, laser, tOn, kb, kbOn, typingTo, down, held, game, relGame, clicked, bareUp, carrying>>
vars == <<phys, relayUp, grabbed, typing, screensDown, seat, kwin, lost, focus, remote, remoteHeld,
          frunner, frunnerHeld, vdev, nodeHeld, drv, drvDown, paused, pointerOn, seen, spent, laser, tOn, kb, kbOn,
          typingTo, down, held, game, relGame, clicked, bareUp, carrying>>

Keyboard == Kind \in {"key", "mod", "host"}
\* the relay reads the device: a pass-through keyboard only while grabbed (else Steam reads it raw)
Reaches == relayUp /\ (Kind \in {"key", "mod"} => grabbed)
Active == pointerOn /\ ~paused  \* state["pointer"]

TypeOK == /\ \A v \in {phys, relayUp, grabbed, typing, screensDown, seat, kwin, lost, focus, remote, remoteHeld,
                       frunner, frunnerHeld, vdev, nodeHeld, drv, drvDown, paused, pointerOn, seen, spent, kb,
                       game, relGame, bareUp, carrying} : v \in BOOLEAN
          /\ clicked \in {"none", "with", "without"}
          /\ laser \in Places \cup {"none"} /\ tOn \in Places \cup {"none"} /\ kbOn \in Places \cup {"none"}
          /\ typingTo \in Places /\ down \in [Places -> BOOLEAN] /\ held \in [Places -> SUBSET Sources]

Init == /\ phys = FALSE /\ relayUp = TRUE /\ typing \in BOOLEAN /\ focus \in BOOLEAN
        /\ grabbed = (IF Kind \in {"key", "mod"} THEN typing ELSE Kind = "button")
        /\ screensDown = FALSE /\ seat = FALSE /\ kwin = FALSE /\ lost = FALSE
        /\ remote = FALSE /\ remoteHeld = FALSE /\ frunner = FALSE /\ frunnerHeld = FALSE
        /\ vdev = FALSE /\ nodeHeld = FALSE /\ drv = FALSE /\ drvDown = FALSE
        /\ paused = FALSE /\ pointerOn \in (IF Kind = "button" THEN BOOLEAN ELSE {FALSE})
        /\ seen = FALSE /\ spent = FALSE /\ tOn = "none" /\ kb = FALSE /\ kbOn = "none"
        /\ laser \in (IF Kind = "touch" THEN Places \cup {"none"} ELSE {"none"})
        /\ typingTo \in (IF Kind = "touch" THEN Places ELSE {"desktop"})
        /\ down = [t \in Places |-> FALSE] /\ held = [t \in Places |-> {}]
        /\ game = FALSE /\ relGame = FALSE /\ clicked = "none" /\ bareUp = FALSE /\ carrying = FALSE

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
  /\ Keyboard /\ focus /\ focus' = FALSE
  /\ UNCHANGED <<phys, relayUp, grabbed, typing, screensDown, seat, kwin, lost, remote, remoteHeld, frunner, frunnerHeld,
                 vdev, nodeHeld, drv, drvDown, paused, pointerOn>>
\* keyboard_enter sends the releases owed (ft_lost_keys_take)
FocusEnter ==
  /\ Keyboard /\ ~focus /\ focus' = TRUE
  /\ IF lost THEN kwin' = FALSE /\ lost' = FALSE ELSE UNCHANGED <<kwin, lost>>  \* (seat is up: no press without focus)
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

\* Touch modifiers. A source puts the key down on target t, or lets go of it there: ft_holds_press and
\* ft_holds_release, so it's down there while anyone holds it.
Put(t, src) == held' = [held EXCEPT ![t] = @ \cup {src}] /\ down' = [down EXCEPT ![t] = TRUE]
Let(t, src) == held' = [held EXCEPT ![t] = @ \ {src}] /\ down' = [down EXCEPT ![t] = held'[t] # {}]
TouchSame == UNCHANGED <<phys, relayUp, grabbed, typing, screensDown, seat, kwin, lost, focus, remote, remoteHeld,
                         frunner, frunnerHeld, vdev, nodeHeld, drv, drvDown, paused, pointerOn>>
\* the relay's touch set reaches ft-screens (touch_tell: empty while paused or while it knows of a VR
\* game); a button let go is no longer spent
RelaySays == phys /\ ~paused /\ ~relGame
Hear ==
  /\ Kind = "touch" /\ relayUp /\ seen # RelaySays
  /\ seen' = RelaySays /\ spent' = (spent /\ seen')
  /\ UNCHANGED <<laser, tOn, kb, kbOn, typingTo, down, held, game, relGame, clicked, bareUp, carrying>> /\ TouchSame
\* ...and a set not heard for 3 s is empty (TOUCH_QUIET_MS: the relay went)
Lapse ==
  /\ Kind = "touch" /\ ~relayUp /\ seen /\ seen' = FALSE /\ spent' = FALSE
  /\ UNCHANGED <<laser, tOn, kb, kbOn, typingTo, down, held, game, relGame, clicked, bareUp, carrying>> /\ TouchSame
\* the laser goes onto a panel, another, or off them (or ft-screens pauses, hides, a gamepad mode)
LaserMoves ==
  /\ Kind = "touch" /\ laser' \in (Places \cup {"none"}) \ {laser}
  /\ UNCHANGED <<seen, spent, tOn, kb, kbOn, typingTo, down, held, game, relGame, clicked, bareUp, carrying>> /\ TouchSame
\* ft-screens' touch_step (ft_touch_update): held where the laser is while seen and not spent; let go
\* where it's held when not, or the laser went elsewhere (then held again there: the next step)
\* While Move All Windows carries, the touch holds nothing (touchmods.h's ft_touch_decide: the thumb on its
\* way from Y to the stick brushes A, B and X): what's down comes up there, and goes down again after.
Wanted == seen /\ ~spent /\ laser # "none" /\ ~game /\ ~carrying
TouchStep ==
  /\ Kind = "touch"
  /\ \/ tOn # "none" /\ (~Wanted \/ tOn # laser) /\ Let(tOn, "touch") /\ tOn' = "none"
     \/ tOn = "none" /\ Wanted /\ Put(laser, "touch") /\ tOn' = laser
  /\ UNCHANGED <<seen, spent, laser, kb, kbOn, typingTo, game, relGame, clicked, bareUp, carrying>> /\ TouchSame
\* the keyboard's Shift: down where typing goes, up where it went down (handle_key)
KbPress ==
  /\ Kind = "touch" /\ relayUp /\ ~kb /\ kb' = TRUE /\ kbOn' = typingTo /\ Put(typingTo, "keys")
  /\ UNCHANGED <<seen, spent, laser, tOn, typingTo, game, relGame, clicked, bareUp, carrying>> /\ TouchSame
KbRelease ==
  /\ Kind = "touch" /\ relayUp /\ kb /\ kb' = FALSE /\ kbOn' = "none"
  /\ IF kbOn # "none" THEN Let(kbOn, "keys") ELSE UNCHANGED <<down, held>>
  /\ UNCHANGED <<seen, spent, laser, tOn, typingTo, game, relGame, clicked, bareUp, carrying>> /\ TouchSame
\* typing moves (with the keyboard's Shift up); a remote display it leaves lets go of the keys' keys there,
\* and keeps the touch's if its backend can (remote_blur: "blur keep"): it comes up only the touch's way.
\* Another backend lets go of every key there, and ft-screens forgets the touch's (it's pressed again).
TypingMoves ==
  /\ Kind = "touch" /\ ~kb /\ typingTo' \in Places \ {typingTo}
  /\ IF typingTo \in Keeps
       THEN /\ held' = [held EXCEPT ![typingTo] = @ \ {"keys"}]
            /\ down' = [down EXCEPT ![typingTo] = held'[typingTo] # {}]
            /\ UNCHANGED tOn
     ELSE IF typingTo # "desktop"
       THEN /\ held' = [held EXCEPT ![typingTo] = {}] /\ down' = [down EXCEPT ![typingTo] = FALSE]
            /\ tOn' = IF tOn = typingTo THEN "none" ELSE tOn
       ELSE UNCHANGED <<down, held, tOn>>
  /\ bareUp' = (bareUp \/ (tOn \in Keeps /\ down[tOn] /\ ~down'[tOn]))
  /\ UNCHANGED <<seen, spent, laser, kb, kbOn, game, relGame, clicked, carrying>> /\ TouchSame
\* a VR game starts or ends; the relay hears of it later (its "vrgame" heartbeat)
GameFlips ==
  /\ Kind = "touch" /\ game' = ~game
  /\ UNCHANGED <<seen, spent, laser, tOn, kb, kbOn, typingTo, down, held, relGame, clicked, bareUp, carrying>> /\ TouchSame
RelayLearnsGame ==
  /\ Kind = "touch" /\ relayUp /\ relGame # game /\ relGame' = game
  /\ UNCHANGED <<seen, spent, laser, tOn, kb, kbOn, typingTo, down, held, game, clicked, bareUp, carrying>> /\ TouchSame
\* Move All Windows starts (with right Y touched, either trigger on a panel: its press goes to no app)
\* or ends (the trigger's release, a pause, a reset)
CarryFlips ==
  /\ Kind = "touch" /\ carrying' = ~carrying
  /\ UNCHANGED <<seen, spent, laser, tOn, kb, kbOn, typingTo, down, held, game, relGame, clicked, bareUp>> /\ TouchSame
\* the right laser clicks its panel while touched there: ft-screens puts the touch where the laser is
\* first (FT_TOUCH_SYNC runs touch_step), so no step is left to take as the click goes
Click ==
  /\ Kind = "touch" /\ Wanted /\ ~ENABLED TouchStep
  /\ clicked' = IF tOn = laser /\ down[laser] THEN "with" ELSE "without"
  /\ UNCHANGED <<seen, spent, laser, tOn, kb, kbOn, typingTo, down, held, game, relGame, bareUp, carrying>> /\ TouchSame

Next == \/ /\ \/ Press \/ Release \/ Reconcile \/ TypingFlip \/ ApplyRoles \/ FocusLeave \/ FocusEnter \/ RemoteOn
              \/ RemoteOff \/ FrunnerOpen \/ FrunnerClose \/ Pause \/ Resume \/ PointerOff \/ PointerOn
              \/ RelayDies
           /\ UNCHANGED TVars
        \* a new relay: ft-screens' "keys release" lets go of every key everywhere, the touch's and the
        \* keyboard's included; a touch still seen holds nothing until let go (ft_touch_letgo)
        \/ /\ RelayStarts
           /\ down' = [t \in Places |-> FALSE] /\ held' = [t \in Places |-> {}] /\ tOn' = "none" /\ kbOn' = "none"
           /\ spent' = seen /\ relGame' = FALSE   \* (a new relay knows of no game yet)
           /\ UNCHANGED <<seen, laser, kb, typingTo, game, clicked, bareUp, carrying>>
        \/ Hear \/ Lapse \/ LaserMoves \/ TouchStep \/ KbPress \/ KbRelease \/ TypingMoves
        \/ GameFlips \/ RelayLearnsGame \/ Click \/ CarryFlips

Spec == Init /\ [][Next]_vars

\* The key is up, the relay runs and has nothing left to reconcile: then nothing has it down,
\* save a release ft-screens owes KWin until it has focus again (DEE-222).
Settled == ~phys /\ relayUp /\ ~screensDown
DesktopComesUp == Settled => (~seat /\ (~kwin \/ lost) /\ ~remoteHeld /\ ~frunnerHeld)
VirtualComesUp == Settled => ~vdev
DriverComesUp  == Settled => ~drv
\* Touch modifiers. The key is down on a target exactly while a source holds it there: the touch where
\* ft-screens holds it, the keyboard where its press went. So it comes up where it went down, and a
\* keyboard's Shift let go doesn't drop the touch's, nor the other way round.
HeldWhileHeld == Kind = "touch" => \A t \in Places : down[t] = (tOn = t \/ kbOn = t)
\* With the relay caught up and ft-screens' step done, the touch holds the key exactly while touched,
\* not paused nor spent, in no VR game, with the laser on a panel, and on that panel.
TouchFollowsLaser ==
  (Kind = "touch" /\ relayUp /\ relGame = game /\ seen = RelaySays /\ ~ENABLED TouchStep) =>
    /\ (tOn # "none") = (phys /\ ~paused /\ ~game /\ ~spent /\ ~carrying /\ laser # "none")
    /\ (tOn # "none" => tOn = laser)
\* In a VR game the touch holds nothing, once ft-screens' step is done, whatever the relay says.
NoTouchInGame == (Kind = "touch" /\ game /\ ~ENABLED TouchStep) => tOn = "none"
\* While Move All Windows carries, the touch holds nothing, once ft-screens' step is done.
NoTouchInCarry == (Kind = "touch" /\ carrying /\ ~ENABLED TouchStep) => tOn = "none"
\* A click while touched on a panel has the key down there.
ClickHasTouch == clicked # "without"
\* The touch's key comes up on a Moonlight stream only the touch's way.
NoBareUp == ~bareUp
\* Nothing touched or typed, and caught up: nothing is down anywhere.
TouchComesUp ==
  (Kind = "touch" /\ relayUp /\ ~phys /\ ~kb /\ ~seen /\ ~ENABLED TouchStep) => \A t \in Places : ~down[t]
=============================================================================
