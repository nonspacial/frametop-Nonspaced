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
              not the touch's (r1: "blur keep", which a Moonlight stream, a KWin window and a
              Together panel know); a Mac (r2) lets go of every key,
              and the touch presses its own again. A VR game shuts the touch out in ft-screens itself
              (g_gameRunning), whatever a new relay thinks. A laser's click reaches its panel only
              after ft-screens has put the touch where the laser is (FT_TOUCH_SYNC).
              Typing may move with the keyboard's key held, and the keyboard's may be Right Shift,
              another key on the same host, whose Shift bit a Moonlight stream (r1) sends with every key
              (stream/streamkeys.h: either side's key held). The shared clipboard goes to a remote display
              with typing alone, not a touch's key (clipAt; ft-stream's "key C V touch"). A remote
              display's stream restarts, or a new display takes its index, with nothing of ours down on
              its host after (StreamRestarts: ft-screens forgets what it held there, and the touch presses
              its own again); r1's stream ends and a new one connects in three steps (conn), as Moonlight
              takes input before its first picture. The laser moves from a panel's popup back onto its
              window (PopupMove: the window's enter, then the popup's leave, in one poll; ft-screens
              follows the overlay the laser is on, touchmods.h's ft_touch_aim), and a popup the laser is
              on closes (PopupGoes). A new relay lets go of the touch's key its own way (RelayBare).
              r1's socket may fill (stall), and what ft-screens sends there waits in a queue of Cap places
              (qn wait), which takes a message or turns it away: a press its host has down keeps a place
              for its release, and so do typing's focus there (fKept: one place however many clicks say
              "focus" again, Refocus) and the keyboard's Right Shift (rDown). A press its host turns away
              (its queue full, or its stream not taking input yet) isn't held there, and its release goes
              nowhere either: the touch presses its own again each step until it's taken, a click that
              would go without it goes nowhere meanwhile, and the keyboard's is up there while held
              (sLost). A click counts as modified only if the host has the key down. Someone of a Together
              room given a remote display's host is a third holder of the key there (peer, pOn; FT_BY_PEER,
              ft_touch_peer_send): they press and let go of it on either remote display, a blur keep drops
              their hold as it does the keyboard's, and a new relay's "keys release" lets go of it.
              Each fix's undoing is a one-line swap (the Undo comments); docs/charts/G3-input.md lists the
              rules and what holds each.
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
  carrying,    \* Move All Windows carries the room (Y's touch and a trigger, or the bar menu's row, #29)
  kbR,         \* the keyboard's key is Right Shift (another key than the touch's Left Shift), not Left
  mask,        \* the Shift bit r1's Moonlight stream sends with each key (streamkeys.h's modifiers)
  aim,         \* where the right laser really is ("none", or one of Places); laser is ft-screens' idea of it
  onPopup,     \* ...on a popup of that panel, not its window
  clipAt,      \* the remote displays the desktop's clipboard went to and hasn't come back from (sharedclip.h)
  conn,        \* r1's stream: "live", "down" (it ended; the new one doesn't take input yet), "input" (it does, no picture yet)
  stall,       \* r1's socket has no room now: what's sent there waits (remote.c's queue)
  qn,          \* ...how many messages wait there (0 to Cap)
  rDown,       \* r1's host has the keyboard's Right Shift down (its press went)
  fKept,       \* typing's focus went to r1 (its "focus", or a typing key's press there): its blur keeps a place
  fMore,       \* ...and the places it keeps beyond that one (0 with FocusOnce)
  sLost,       \* the keyboard's Left Shift press to r1 was turned away (its queue full): it's up there while held
  peer,        \* someone of a Together room holds the key (Left Shift) on the display they were given
  pOn          \* ...where ft-screens counts it held for them ("none": not held, refused, dropped or forgotten)

Places == {"desktop", "r1", "r2"}
Keeps == {"r1"}   \* the remote displays that keep a touch's keys as typing leaves (ft_touch_blur)
Remotes == {"r1", "r2"}
Sources == {"keys", "touch", "peer"}
Cap == 3   \* the places in r1's queue (remote.c's FT_REMOTE_QUEUE, 64 there)
Sock == <<stall, qn, rDown, fKept, fMore, sLost>>
TVars == <<seen, spent, laser, tOn, kb, kbOn, typingTo, down, held, game, relGame, clicked, bareUp, carrying,
           kbR, mask, aim, onPopup, clipAt, conn, stall, qn, rDown, fKept, fMore, sLost, peer, pOn>>
vars == <<phys, relayUp, grabbed, typing, screensDown, seat, kwin, lost, focus, remote, remoteHeld,
          frunner, frunnerHeld, vdev, nodeHeld, drv, drvDown, paused, pointerOn, seen, spent, laser, tOn, kb, kbOn,
          typingTo, down, held, game, relGame, clicked, bareUp, carrying, kbR, mask, aim, onPopup, clipAt, conn,
          stall, qn, rDown, fKept, fMore, sLost, peer, pOn>>

Keyboard == Kind \in {"key", "mod", "host"}
\* the relay reads the device: a pass-through keyboard only while grabbed (else Steam reads it raw)
Reaches == relayUp /\ (Kind \in {"key", "mod"} => grabbed)
Active == pointerOn /\ ~paused  \* state["pointer"]

TypeOK == /\ \A v \in {phys, relayUp, grabbed, typing, screensDown, seat, kwin, lost, focus, remote, remoteHeld,
                       frunner, frunnerHeld, vdev, nodeHeld, drv, drvDown, paused, pointerOn, seen, spent, kb,
                       game, relGame, bareUp, carrying, kbR, mask, onPopup, stall, rDown, fKept, sLost, peer} : v \in BOOLEAN
          /\ qn \in 0..Cap /\ fMore \in 0..Cap
          /\ aim \in Places \cup {"none"} /\ clipAt \subseteq Remotes /\ conn \in {"live", "down", "input"}
          /\ clicked \in {"none", "with", "without"}
          /\ laser \in Places \cup {"none"} /\ tOn \in Places \cup {"none"} /\ kbOn \in Places \cup {"none"}
          /\ pOn \in Remotes \cup {"none"}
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
        /\ kbR = FALSE /\ mask = FALSE /\ aim = laser /\ onPopup = FALSE /\ clipAt = {typingTo} \cap Remotes
        /\ conn = "live" /\ stall = FALSE /\ qn = 0 /\ rDown = FALSE /\ fKept = (typingTo = "r1") /\ fMore = 0 /\ sLost = FALSE
        /\ peer = FALSE /\ pOn = "none"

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

\* Touch modifiers. A remote display's host takes ft-screens' keys while its stream takes input: r2 always
\* (its restart is one step, StreamRestarts), r1 save from its stream's end until the new one takes input
\* (remote.c's ready; nothing goes there meanwhile, conn).
Accepts(t) == t # "r1" \/ conn # "down"
\* r1's queue (remote.c's say_ordered). A message to r1 meets its socket full (stall) or messages waiting
\* before it (Queues): it waits, in order, in one of Cap places, and goes as there's room (Room, Flush), so
\* to the host what's taken is as if it went at once (a disconnect drops what waits, and the host lets go
\* of everything then). With Reserve, each press r1's host has down keeps a place for its release (Kept:
\* the Left Shift, the Right Shift, typing's focus, whose blur brings the clipboard back): a press is taken
\* only while its release would find room too, a release goes in its press's place, and one whose press was
\* turned away goes nowhere. Undo Reserve (as before: half the places for presses and half for releases,
\* whatever was down before the socket filled, and a turned-away press's release took a place):
\*   Reserve == FALSE
\* Undo the queue (no queue, a message meeting a full socket dropped, as before: issue #36): Dropping == TRUE
Reserve == TRUE
Dropping == FALSE
Queues == stall \/ qn > 0
Kept == (IF down["r1"] THEN 1 ELSE 0) + (IF rDown THEN 1 ELSE 0) + (IF fKept THEN 1 ELSE 0) + fMore
\* a press to r1 is taken (`more`: places it keeps besides its release's: a typing key's, for the blur)
PressGoes(more) == IF Dropping THEN ~stall
                   ELSE IF Reserve THEN qn + Kept + (IF Queues THEN 2 ELSE 1) + more <= Cap
                   ELSE ~Queues \/ qn < Cap \div 2
\* a release to r1 of what its host has down (`had`), or of a press that was turned away
ReleaseGoes(had) == IF Dropping THEN ~stall ELSE IF Reserve THEN had ELSE ~Queues \/ qn < Cap
\* typing's blur there, letting go of what keeps places (`frees`) or not
BlurGoes(frees) == IF Dropping THEN ~stall
                   ELSE IF Reserve THEN frees \/ qn + Kept + (IF Queues THEN 1 ELSE 0) <= Cap
                   ELSE ~Queues \/ qn < Cap
\* what a message taken does to the queue
Waits(goes) == qn' = IF goes /\ Queues /\ ~Dropping THEN qn + 1 ELSE qn
\* Refused: a press r1's host turns away (its queue full, or its stream not taking input yet) isn't held
\* there (touchmods.h's ft_touch_refused, ft_touch_relay_send): nobody holds it, the keyboard's Left Shift is
\* up there while held (sLost), and the touch's is pressed again by its next step once it would be taken
\* (TouchStep). Undo Refused (as before: held all the same, sLost for either, the touch counting it down there):
\*   Refused == FALSE
Refused == TRUE
\* src's press of the key to t is taken: anywhere but r1, where a source holds it already (nothing is sent), or
\* r1 taking input with room for it
PutGoes(t, more) == t # "r1" \/ held[t] # {} \/ (Accepts(t) /\ PressGoes(more))
\* The host of t gets the key's state v from ft-screens, where its message goes (`msg`: the holds changed
\* there), for source src. r1's through its queue: a press turned away leaves the key up there (sLost: with
\* Refused, the keyboard's alone, and a keyboard's message that goes clears it).
Say(t, msg, v, more, src) ==
  IF t = "r1" /\ msg /\ Accepts(t)
    THEN LET goes == IF v THEN PressGoes(more) ELSE ReleaseGoes(down["r1"])
         IN /\ down' = [down EXCEPT !["r1"] = IF goes THEN v ELSE @]
            /\ Waits(goes)
            /\ sLost' = IF (Refused /\ src = "touch") \/ src = "peer" THEN sLost ELSE (v /\ ~goes)
    ELSE /\ down' = [down EXCEPT ![t] = IF msg /\ Accepts(t) THEN v ELSE @]
         /\ UNCHANGED qn
         /\ sLost' = IF Refused /\ src = "keys" THEN FALSE ELSE sLost
\* A remote display other than r1, or the desktop, gets v (no queue).
HostGets(t, v) == down' = [down EXCEPT ![t] = IF ~Accepts(t) THEN @ ELSE v]
\* A source puts the key down on target t, or lets go of it there: ft_holds_press and ft_holds_release, so
\* it's sent there with the first to hold it and the last to let go.
Put(t, src, more) ==
  IF Refused /\ ~PutGoes(t, more)
    THEN /\ UNCHANGED <<held, down, qn>> /\ sLost' = (sLost \/ (src = "keys" /\ Accepts(t)))   \* (r1 not taking input: forgotten as it does)
    ELSE /\ held' = [held EXCEPT ![t] = @ \cup {src}] /\ Say(t, held[t] = {}, TRUE, more, src)
Let(t, src) == held' = [held EXCEPT ![t] = @ \ {src}] /\ Say(t, held[t] = {src}, FALSE, 0, src)
\* the keyboard's Right Shift is down on t (another key than the touch's Left Shift), as its host has it
DownR(t) == IF t = "r1" THEN rDown ELSE kb /\ kbR /\ kbOn = t /\ Accepts(t)
\* r1's Shift bit after each step: either side's Shift held there (streamkeys.h's Put). Undo item 8: the
\* bit of the key that changed last, as before:
\*   IF down'["r1"] # down["r1"] THEN down'["r1"] ELSE IF DownR("r1")' # DownR("r1") THEN DownR("r1")' ELSE mask
MaskStep == mask' = (down'["r1"] \/ DownR("r1")')
\* what a touch action leaves alone, and r1's Shift bit after it (last in each: it reads the others' new values)
OthersBase == /\ UNCHANGED <<phys, relayUp, grabbed, typing, screensDown, seat, kwin, lost, focus, remote, remoteHeld,
                             frunner, frunnerHeld, vdev, nodeHeld, drv, drvDown, paused, pointerOn>>
              /\ MaskStep
OthersSame == UNCHANGED peer /\ OthersBase
TouchKeep == UNCHANGED conn /\ OthersSame
TouchSame == UNCHANGED pOn /\ TouchKeep
\* A touch's key going down on t sends the desktop's clipboard there? Not with the touch's mark (ft-stream's
\* "key C V touch"). Undo item 1: clipAt \cup ({t} \cap Remotes)
TouchClip(t) == clipAt
\* the relay's touch set reaches ft-screens (touch_tell: empty while paused or while it knows of a VR
\* game); a button let go is no longer spent
RelaySays == phys /\ ~paused /\ ~relGame
Hear ==
  /\ Kind = "touch" /\ relayUp /\ seen # RelaySays
  /\ seen' = RelaySays /\ spent' = (spent /\ seen')
  /\ UNCHANGED <<laser, tOn, kb, kbOn, typingTo, down, held, game, relGame, clicked, bareUp, carrying, kbR, aim, onPopup, clipAt>>
  /\ UNCHANGED Sock /\ TouchSame
\* ...and a set not heard for 3 s is empty (TOUCH_QUIET_MS: the relay went)
Lapse ==
  /\ Kind = "touch" /\ ~relayUp /\ seen /\ seen' = FALSE /\ spent' = FALSE
  /\ UNCHANGED <<laser, tOn, kb, kbOn, typingTo, down, held, game, relGame, clicked, bareUp, carrying, kbR, aim, onPopup, clipAt>>
  /\ UNCHANGED Sock /\ TouchSame
\* the laser goes onto a panel, another, or off them (or ft-screens pauses, hides, a gamepad mode); ft-screens
\* sees it so
LaserMoves ==
  /\ Kind = "touch" /\ aim' \in (Places \cup {"none"}) \ {aim} /\ laser' = aim' /\ onPopup' = FALSE
  /\ UNCHANGED <<seen, spent, tOn, kb, kbOn, typingTo, down, held, game, relGame, clicked, bareUp, carrying, kbR, clipAt>>
  /\ UNCHANGED Sock /\ TouchSame
\* the laser goes onto the panel's popup, or from it back onto its window: in one poll, the window's leave
\* then the popup's enter, or the window's enter then the popup's leave (the window is polled first). Undo
\* item 9 (a leave clears the panel, whichever of its overlays it's from):
\*   laser' = IF onPopup THEN "none" ELSE laser
PopupMove ==
  /\ Kind = "touch" /\ aim # "none" /\ onPopup' = ~onPopup
  /\ laser' = laser
  /\ UNCHANGED <<seen, spent, tOn, kb, kbOn, typingTo, down, held, game, relGame, clicked, bareUp, carrying, kbR, aim, clipAt>>
  /\ UNCHANGED Sock /\ TouchSame
\* ft-screens' touch_step (ft_touch_keys): held where the laser is while seen and not spent; let go
\* where it's held when not, or the laser went elsewhere (then held again there: the next step)
\* While Move All Windows carries, the touch holds nothing (touchmods.h's ft_touch_decide: the thumb on its
\* way from Y to the stick brushes A, B and X): what's down comes up there, and goes down again after.
Wanted == seen /\ ~spent /\ laser # "none" /\ ~game /\ ~carrying
TouchStep ==
  /\ Kind = "touch"
  /\ \/ tOn # "none" /\ (~Wanted \/ tOn # laser) /\ Let(tOn, "touch") /\ tOn' = "none" /\ UNCHANGED clipAt
     \/ tOn = "none" /\ Wanted /\ (~Refused \/ PutGoes(laser, 0)) /\ Put(laser, "touch", 0) /\ tOn' = laser
        /\ clipAt' = TouchClip(laser)
  /\ UNCHANGED <<seen, spent, laser, kb, kbOn, typingTo, game, relGame, clicked, bareUp, carrying, kbR, aim, onPopup,
                 stall, rDown, fKept, fMore>>
  /\ TouchSame
\* the keyboard's Shift, left or right: down where typing goes, up where it went down (handle_key). Its press
\* on a remote display is typing's: the clipboard goes there (ft-stream's g_clip.Focus); on r1 only if its
\* message went, keeping a place for the blur that brings it back (fKept).
KbPress ==
  /\ Kind = "touch" /\ relayUp /\ ~kb /\ kb' = TRUE /\ kbOn' = typingTo /\ kbR' \in BOOLEAN
  /\ LET more == IF typingTo = "r1" /\ ~fKept THEN 1 ELSE 0
     IN IF kbR'
          THEN /\ UNCHANGED <<down, held, sLost>>
               /\ IF typingTo = "r1" /\ Accepts("r1")
                    THEN /\ rDown' = PressGoes(more) /\ Waits(rDown') /\ fKept' = (fKept \/ rDown')
                    ELSE UNCHANGED <<rDown, qn, fKept>>
          ELSE /\ Put(typingTo, "keys", more) /\ UNCHANGED rDown
               /\ fKept' = (fKept \/ (typingTo = "r1" /\ down'["r1"] /\ ~down["r1"]))
  /\ clipAt' = clipAt \cup ({typingTo} \cap (Remotes \ {"r1"})) \cup (IF typingTo = "r1" /\ fKept' THEN {"r1"} ELSE {})
  /\ UNCHANGED <<seen, spent, laser, tOn, typingTo, game, relGame, clicked, bareUp, carrying, aim, onPopup, stall, fMore>>
  /\ TouchSame
KbRelease ==
  /\ Kind = "touch" /\ relayUp /\ kb /\ kb' = FALSE /\ kbOn' = "none" /\ kbR' = FALSE
  /\ IF kbOn # "none" /\ ~kbR THEN Let(kbOn, "keys") /\ UNCHANGED rDown
     ELSE IF kbOn = "r1" /\ kbR /\ Accepts("r1")
       THEN LET goes == ReleaseGoes(rDown) IN /\ rDown' = (rDown /\ ~goes) /\ Waits(goes) /\ UNCHANGED <<down, held, sLost>>
       ELSE UNCHANGED <<down, held, rDown, qn, sLost>>
  /\ UNCHANGED <<seen, spent, laser, tOn, typingTo, game, relGame, clicked, bareUp, carrying, aim, onPopup, clipAt,
                 stall, fKept, fMore>>
  /\ TouchSame
\* typing moves, the keyboard's key held or not; a remote display it leaves lets go of the keys' keys there
\* (the keyboard's Shift comes up there), and keeps the touch's if its backend can (remote_blur: "blur keep"):
\* it comes up only the touch's way. A Mac lets go of every key there, and ft-screens forgets the touch's
\* (it's pressed again). The desktop keeps the keyboard's: its release goes there (handle_key's desk). The
\* clipboard comes back from where typing left, and goes where it goes ("blur", "focus").
\* Through r1's queue: its blur lets go of the keys' Left Shift, the Right Shift and typing's focus there,
\* each in its place; typing's focus going there ("focus") is a press, keeping a place for the blur.
TypingMoves ==
  /\ Kind = "touch" /\ typingTo' \in Places \ {typingTo}
  /\ IF typingTo \in Keeps
       THEN LET goes == Accepts("r1") /\ BlurGoes((down["r1"] /\ held["r1"] \subseteq {"keys", "peer"}) \/ rDown \/ fKept)
            IN /\ held' = [held EXCEPT ![typingTo] = @ \ {"keys", "peer"}]
               /\ pOn' = IF pOn = typingTo THEN "none" ELSE pOn
               /\ down' = [down EXCEPT !["r1"] = IF goes THEN held'["r1"] # {} /\ @ ELSE @]
               /\ UNCHANGED tOn
               /\ kbOn' = IF kbOn = typingTo THEN "none" ELSE kbOn
               /\ Waits(goes) /\ rDown' = (rDown /\ ~goes) /\ fKept' = (fKept /\ ~goes)
               /\ fMore' = IF goes THEN 0 ELSE fMore
               /\ sLost' = (sLost /\ held'["r1"] # {})
               /\ clipAt' = (clipAt \ (IF goes THEN {"r1"} ELSE {})) \cup ({typingTo'} \cap Remotes)
     ELSE /\ IF typingTo # "desktop"
               THEN /\ held' = [held EXCEPT ![typingTo] = {}] /\ HostGets(typingTo, FALSE)
                    /\ tOn' = IF tOn = typingTo THEN "none" ELSE tOn
                    /\ kbOn' = IF kbOn = typingTo THEN "none" ELSE kbOn
                    /\ pOn' = IF pOn = typingTo THEN "none" ELSE pOn
               ELSE UNCHANGED <<down, held, tOn, kbOn, pOn>>
          /\ UNCHANGED <<rDown, sLost, fMore>>
          /\ IF typingTo' = "r1" /\ Accepts("r1")
               THEN LET goes == PressGoes(0)
                    IN /\ Waits(goes) /\ fKept' = goes
                       /\ clipAt' = (clipAt \ {typingTo}) \cup (IF goes THEN {"r1"} ELSE {})
               ELSE /\ UNCHANGED <<qn, fKept>>
                    /\ clipAt' = (clipAt \ {typingTo}) \cup ({typingTo'} \cap (Remotes \ {"r1"}))
  /\ bareUp' = (bareUp \/ (tOn \in Keeps /\ down[tOn] /\ ~down'[tOn]))
  /\ UNCHANGED <<seen, spent, laser, kb, game, relGame, clicked, carrying, kbR, aim, onPopup, stall>> /\ TouchKeep
\* r2's stream ends and starts again (a drop, ft-stream restarting; or a new display at its index), in one
\* step: nothing of ours is down on its host now, nor has it the clipboard. ft-screens hears so as it ends
\* and as the new one takes input (ft_screens_remote_reset): nobody holds anything there, and the touch forgets
\* its key there, to press it again with its next step. Undo item 4a (the holds kept):
\*   held' = held /\ kbOn' = kbOn, and item 4b (the touch's kept): tOn' = tOn /\ held' = [held EXCEPT ![t] = @ \cap {"touch"}]
StreamRestarts ==
  /\ Kind = "touch" /\ \E t \in {"r2"} :
       /\ down' = [down EXCEPT ![t] = FALSE]
       /\ held' = [held EXCEPT ![t] = {}] /\ kbOn' = (IF kbOn = t THEN "none" ELSE kbOn)
       /\ tOn' = (IF tOn = t THEN "none" ELSE tOn) /\ pOn' = (IF pOn = t THEN "none" ELSE pOn)
       /\ clipAt' = clipAt \ {t}
  /\ UNCHANGED <<seen, spent, laser, kb, typingTo, game, relGame, clicked, bareUp, carrying, kbR, aim, onPopup>>
  /\ UNCHANGED Sock /\ TouchKeep
\* ft-screens forgets what it holds on remote display t (ft_screens_remote_reset)
Forget(t) == /\ held' = [held EXCEPT ![t] = {}] /\ kbOn' = (IF kbOn = t THEN "none" ELSE kbOn)
             /\ tOn' = (IF tOn = t THEN "none" ELSE tOn) /\ pOn' = (IF pOn = t THEN "none" ELSE pOn)
\* r1's stream in three steps. It ends (a drop, ft-stream restarting, a new display at its index): its host
\* lets go of everything, what waited in its socket goes nowhere, and ft-screens forgets what it held there
\* (remote.c's disconnect). Nothing goes there until the new one takes input.
StreamEnds ==
  /\ Kind = "touch" /\ conn # "down" /\ conn' = "down"
  /\ Forget("r1") /\ down' = [down EXCEPT !["r1"] = FALSE] /\ clipAt' = clipAt \ {"r1"}
  /\ stall' = FALSE /\ qn' = 0 /\ rDown' = FALSE /\ fKept' = FALSE /\ fMore' = 0 /\ sLost' = FALSE
  /\ UNCHANGED <<seen, spent, laser, kb, typingTo, game, relGame, clicked, bareUp, carrying, kbR, aim, onPopup>>
  /\ OthersSame
\* The new one takes input (ft-stream's "input", Moonlight's connection up), and later shows its first picture
\* ("state live"). ft-screens forgets what it held there as it takes input (none of it went), and the touch
\* presses its own again with its next step; the picture changes nothing. Undo ForgetAtInput (as before: no gate, what
\* was sent meanwhile reaches the host as it takes input, and ft-screens forgets at the picture):
\*   ForgetAtInput == FALSE
ForgetAtInput == TRUE
StreamInput ==
  /\ Kind = "touch" /\ conn = "down" /\ conn' = "input"
  /\ IF ForgetAtInput THEN Forget("r1") /\ UNCHANGED down
     ELSE down' = [down EXCEPT !["r1"] = held["r1"] # {}] /\ UNCHANGED <<held, kbOn, tOn, pOn>>
  /\ UNCHANGED <<seen, spent, laser, kb, typingTo, game, relGame, clicked, bareUp, carrying, kbR, aim, onPopup, clipAt>>
  /\ UNCHANGED Sock /\ OthersSame
StreamLive ==
  /\ Kind = "touch" /\ conn = "input" /\ conn' = "live"
  /\ IF ForgetAtInput THEN UNCHANGED <<held, kbOn, tOn, pOn>> ELSE Forget("r1")
  /\ UNCHANGED <<seen, spent, laser, kb, typingTo, down, game, relGame, clicked, bareUp, carrying, kbR, aim, onPopup, clipAt>>
  /\ UNCHANGED Sock /\ OthersSame
\* The panel's popup closes (a floating window takes away one that reached past its edge) with the laser
\* on it: the laser is on nothing now, and ft-screens sees so, as the overlay it went onto is no longer
\* one of the panel's (vr.cpp's HandPanel, touchmods.h's ft_touch_aim_still). Undo it (the panel kept by
\* its index): laser' = laser
PopupGoes ==
  /\ Kind = "touch" /\ onPopup /\ onPopup' = FALSE /\ aim' = "none" /\ laser' = "none"
  /\ UNCHANGED <<seen, spent, tOn, kb, kbOn, typingTo, down, held, game, relGame, clicked, bareUp, carrying, kbR, clipAt>>
  /\ UNCHANGED Sock /\ TouchSame
\* a VR game starts or ends; the relay hears of it later (its "vrgame" heartbeat)
GameFlips ==
  /\ Kind = "touch" /\ game' = ~game
  /\ UNCHANGED <<seen, spent, laser, tOn, kb, kbOn, typingTo, down, held, relGame, clicked, bareUp, carrying, kbR, aim, onPopup, clipAt>>
  /\ UNCHANGED Sock /\ TouchSame
RelayLearnsGame ==
  /\ Kind = "touch" /\ relayUp /\ relGame # game /\ relGame' = game
  /\ UNCHANGED <<seen, spent, laser, tOn, kb, kbOn, typingTo, down, held, game, clicked, bareUp, carrying, kbR, aim, onPopup, clipAt>>
  /\ UNCHANGED Sock /\ TouchSame
\* Move All Windows starts (with right Y touched, either trigger on a panel: its press goes to no app)
\* or ends (the trigger's release, a pause, a reset)
CarryFlips ==
  /\ Kind = "touch" /\ carrying' = ~carrying
  /\ UNCHANGED <<seen, spent, laser, tOn, kb, kbOn, typingTo, down, held, game, relGame, clicked, bareUp, kbR, aim, onPopup, clipAt>>
  /\ UNCHANGED Sock /\ TouchSame
\* the right laser clicks its panel while touched there: ft-screens puts the touch where the laser is
\* first (FT_TOUCH_SYNC runs touch_step), so no step is left to take as the click goes
\* (A click on r1 before its new stream takes input goes nowhere: remote.c's ready.) It's modified if the host
\* has the key down. The touch's press its host turned away, tried again by that step to no avail: the click
\* goes nowhere (compositor.c's touch_short), and clicked stays (a press turned away counted as down would
\* give the host an unmodified click under a beam that showed the modifier).
Click ==
  /\ Kind = "touch" /\ Wanted /\ ~ENABLED TouchStep /\ Accepts(laser)
  /\ clicked' = IF tOn # laser THEN clicked ELSE IF down[laser] THEN "with" ELSE "without"
  /\ UNCHANGED <<seen, spent, laser, tOn, kb, kbOn, typingTo, down, held, game, relGame, bareUp, carrying, kbR, aim, onPopup, clipAt>>
  /\ UNCHANGED Sock /\ TouchSame

\* A click on r1's panel while typing goes there says "focus" again (compositor.c's set_key_remote, remote.c's
\* ft_remote_focus). With typing's focus kept there already, it keeps no other place: it goes if the socket has
\* room now, or not at all (ft-stream's clipboard acts once), and changes nothing here; one that was turned
\* away is tried again, as the first. Undo FocusOnce (each "focus" kept another place, so a queue's worth of
\* clicks left no room for any press there until typing left):
\*   FocusOnce == FALSE
FocusOnce == TRUE
Refocus ==
  /\ Kind = "touch" /\ typingTo = "r1" /\ Accepts("r1") /\ (~fKept \/ ~FocusOnce)
  /\ LET goes == PressGoes(0)
     IN /\ Waits(goes)
        /\ IF fKept THEN fMore' = fMore + (IF goes THEN 1 ELSE 0) /\ UNCHANGED fKept
                    ELSE fKept' = goes /\ UNCHANGED fMore
        /\ clipAt' = clipAt \cup (IF goes THEN {"r1"} ELSE {})
  /\ UNCHANGED <<seen, spent, laser, tOn, kb, kbOn, typingTo, down, held, game, relGame, clicked, bareUp, carrying, kbR,
                 aim, onPopup, stall, rDown, sLost>>
  /\ TouchSame

\* A new relay's "keys release" lets the touch's key up bare on a Moonlight stream (no guard: a lone Alt
\* opens the app's menu bar)? Not with the fix: it comes up the touch's way. Undo it (as before, the bulk
\* release first): RelayBare == tOn \in Keeps /\ down[tOn]
RelayBare == FALSE

\* Someone of a Together room given a remote display's host presses the key there, or lets go of it
\* (compositor.c's peer_key, touchmods.h's ft_touch_peer_send): a third holder (FT_BY_PEER), so it goes down there
\* with the first to hold it and up with the last, through r1's queue as the others' do; a press the host turns
\* away isn't held. Undo it (their key straight to the host, outside the holds: their Shift let go under the
\* touch's let go of the touch's there too):
\*   PeerHolds == FALSE
PeerHolds == TRUE
PeerPress ==
  /\ Kind = "touch" /\ ~peer /\ peer' = TRUE
  /\ \E t \in Remotes :
       IF PeerHolds THEN Put(t, "peer", 0) /\ pOn' = (IF "peer" \in held'[t] THEN t ELSE "none")
       ELSE Say(t, TRUE, TRUE, 0, "peer") /\ UNCHANGED held /\ pOn' = (IF down'[t] THEN t ELSE "none")
  /\ UNCHANGED <<seen, spent, laser, tOn, kb, kbOn, typingTo, game, relGame, clicked, bareUp, carrying, kbR, aim, onPopup,
                 clipAt, stall, rDown, fKept, fMore>>
  /\ UNCHANGED conn /\ OthersBase
PeerRelease ==
  /\ Kind = "touch" /\ peer /\ peer' = FALSE /\ pOn' = "none"
  /\ IF pOn = "none" THEN UNCHANGED <<held, down, qn, sLost>>   \* (a release where nobody holds it: nothing changes there)
     ELSE IF PeerHolds THEN Let(pOn, "peer")
     ELSE Say(pOn, TRUE, FALSE, 0, "peer") /\ UNCHANGED held
  /\ UNCHANGED <<seen, spent, laser, tOn, kb, kbOn, typingTo, game, relGame, clicked, bareUp, carrying, kbR, aim, onPopup,
                 clipAt, stall, rDown, fKept, fMore>>
  /\ UNCHANGED conn /\ OthersBase
\* A new relay's "keys release" lets go of their key too, where typing isn't (touchmods.h's ft_touch_release_all:
\* where it is, the blur does). Undo it (as before: the holds were cleared with their key still down on the host):
\*   RelayPeer == FALSE
RelayPeer == TRUE
PeerStays(t) == ~RelayPeer /\ down[t] /\ t = pOn /\ t # typingTo

\* r1's socket fills, has room again, and what waits there goes, one message at a time
Fill ==
  /\ Kind = "touch" /\ conn # "down" /\ ~stall /\ stall' = TRUE
  /\ UNCHANGED <<seen, spent, laser, tOn, kb, kbOn, typingTo, down, held, game, relGame, clicked, bareUp, carrying, kbR, aim,
                 onPopup, clipAt, qn, rDown, fKept, fMore, sLost>>
  /\ TouchSame
Room ==
  /\ Kind = "touch" /\ stall /\ stall' = FALSE
  /\ UNCHANGED <<seen, spent, laser, tOn, kb, kbOn, typingTo, down, held, game, relGame, clicked, bareUp, carrying, kbR, aim,
                 onPopup, clipAt, qn, rDown, fKept, fMore, sLost>>
  /\ TouchSame
Flush ==
  /\ Kind = "touch" /\ ~stall /\ qn > 0 /\ qn' = qn - 1
  /\ UNCHANGED <<seen, spent, laser, tOn, kb, kbOn, typingTo, down, held, game, relGame, clicked, bareUp, carrying, kbR, aim,
                 onPopup, clipAt, stall, rDown, fKept, fMore, sLost>>
  /\ TouchSame
\* A new relay's "keys release" through r1's queue: the touch's key there comes up (in its press's place),
\* and typing's blur there lets go of the rest (in their places). Only these take places in the model
\* (a blur that lets go of nothing kept goes if there's room, and changes nothing here if not).
RelayR1 ==
  LET tUp == tOn = "r1" /\ held["r1"] = {"touch"} /\ down["r1"]
      bUp == typingTo = "r1" /\ ((down["r1"] /\ held["r1"] \cap {"keys", "peer"} # {}) \/ rDown \/ fKept)
      pUp == RelayPeer /\ pOn = "r1" /\ typingTo # "r1" /\ down["r1"]
      n == (IF tUp THEN 1 ELSE 0) + (IF bUp THEN 1 ELSE 0) + (IF pUp THEN 1 ELSE 0)
  IN /\ qn' = IF Queues /\ Accepts("r1") /\ ~Dropping THEN (IF qn + n > Cap THEN Cap ELSE qn + n) ELSE qn
     /\ rDown' = FALSE /\ sLost' = FALSE /\ fKept' = (fKept /\ typingTo # "r1") /\ UNCHANGED stall
     /\ fMore' = IF typingTo = "r1" THEN 0 ELSE fMore

Next == \/ /\ \/ Press \/ Release \/ Reconcile \/ TypingFlip \/ ApplyRoles \/ FocusLeave \/ FocusEnter \/ RemoteOn
              \/ RemoteOff \/ FrunnerOpen \/ FrunnerClose \/ Pause \/ Resume \/ PointerOff \/ PointerOn
              \/ RelayDies
           /\ UNCHANGED TVars
        \* a new relay: ft-screens' "keys release" lets go of every key everywhere, the touch's and the
        \* keyboard's included; a touch still seen holds nothing until let go (ft_touch_letgo); the remote
        \* display typing is on is blurred (its clipboard comes back). The touch's key comes up its own way,
        \* on its target, before the rest (touchmods.h's ft_touch_letgo_keys, a lone Alt's guard first)
        \/ /\ RelayStarts
           /\ down' = [t \in Places |-> PeerStays(t)] /\ held' = [t \in Places |-> {}] /\ tOn' = "none" /\ kbOn' = "none"
           /\ pOn' = "none"
           /\ spent' = seen /\ relGame' = FALSE   \* (a new relay knows of no game yet)
           /\ clipAt' = clipAt \ {typingTo}
           /\ bareUp' = (bareUp \/ RelayBare)
           /\ RelayR1
           /\ UNCHANGED <<seen, laser, kb, typingTo, game, clicked, carrying, kbR, aim, onPopup, conn, peer>>
           /\ MaskStep
        \/ Hear \/ Lapse \/ LaserMoves \/ PopupMove \/ PopupGoes \/ TouchStep \/ KbPress \/ KbRelease \/ TypingMoves
        \/ StreamRestarts \/ StreamEnds \/ StreamInput \/ StreamLive \/ GameFlips \/ RelayLearnsGame \/ Click
        \/ CarryFlips \/ Fill \/ Room \/ Flush \/ Refocus \/ PeerPress \/ PeerRelease

Spec == Init /\ [][Next]_vars

\* The key is up, the relay runs and has nothing left to reconcile: then nothing has it down,
\* save a release ft-screens owes KWin until it has focus again (DEE-222).
Settled == ~phys /\ relayUp /\ ~screensDown
DesktopComesUp == Settled => (~seat /\ (~kwin \/ lost) /\ ~remoteHeld /\ ~frunnerHeld)
VirtualComesUp == Settled => ~vdev
DriverComesUp  == Settled => ~drv
\* Touch modifiers. The key is down on a target exactly while a source holds it there: the touch where
\* ft-screens holds it, the keyboard's (Left Shift) where its press went, someone else's where ft-screens counts
\* it held for them (pOn). So it comes up where it went
\* down, a keyboard's Shift let go doesn't drop the touch's, nor the other way round, and a host whose
\* stream restarted has it down again exactly when ft-screens says so.
\* On r1, a press its full queue turned away leaves the key up there (sLost), and the keyboard's Right Shift is
\* down only while held there.
HeldWhileHeld == Kind = "touch" =>
  /\ \A t \in Places : down[t] = (Accepts(t) /\ (tOn = t \/ (kbOn = t /\ ~kbR /\ ~(t = "r1" /\ sLost)) \/ pOn = t)
                                   /\ ~(~Refused /\ t = "r1" /\ sLost))
  /\ rDown => (kb /\ kbR /\ kbOn = "r1")
\* r1's queue keeps a place for the release of each press its host has down, and for typing's blur (Reserve).
RoomForReleases == qn + Kept <= Cap
\* A press to r1 with its socket free and nothing waiting there is taken: the Left Shift is never turned away
\* then (only a press whose release couldn't find room is, and with nothing waiting it always can).
FreeTakesPress == [][(Kind = "touch" /\ ~Queues /\ ~sLost) => ~sLost']_vars
\* With the relay caught up and ft-screens' step done, the touch holds the key exactly while touched,
\* not paused nor spent, in no VR game, with the laser on a panel, and on that panel (where it really is:
\* a popup and its window are one panel).
\* (With Refused, a press r1 turns away waits for room there: the touch holds it nowhere meanwhile.)
Waiting == Refused /\ tOn = "none" /\ Wanted /\ ~PutGoes(laser, 0)
TouchFollowsLaser ==
  (Kind = "touch" /\ relayUp /\ relGame = game /\ seen = RelaySays /\ ~ENABLED TouchStep /\ ~Waiting) =>
    /\ (tOn # "none") = (phys /\ ~paused /\ ~game /\ ~spent /\ ~carrying /\ aim # "none")
    /\ (tOn # "none" => tOn = aim)
\* In a VR game the touch holds nothing, once ft-screens' step is done, whatever the relay says.
NoTouchInGame == (Kind = "touch" /\ game /\ ~ENABLED TouchStep) => tOn = "none"
\* While Move All Windows carries, the touch holds nothing, once ft-screens' step is done.
NoTouchInCarry == (Kind = "touch" /\ carrying /\ ~ENABLED TouchStep) => tOn = "none"
\* A click while touched on a panel has the key down there.
ClickHasTouch == clicked # "without"
\* The touch's key comes up on a Moonlight stream only the touch's way (typing leaving, a new relay).
NoBareUp == ~bareUp
\* Nothing touched, typed or held by someone else, and caught up: nothing is down anywhere.
TouchComesUp ==
  (Kind = "touch" /\ relayUp /\ ~phys /\ ~kb /\ ~peer /\ ~seen /\ ~ENABLED TouchStep) => (\A t \in Places : ~down[t]) /\ ~rDown
\* A Moonlight stream's Shift bit is on exactly while a Shift, either side's, is down there (item 8).
ShiftBitTrue == Kind = "touch" => mask = (down["r1"] \/ DownR("r1"))
\* Only the remote display typing goes to has the desktop's clipboard (item 1).
ClipWithTyping == clipAt \subseteq {typingTo}
=============================================================================
