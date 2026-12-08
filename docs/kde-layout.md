# A KDE PC's layout follows VR

On a KDE Plasma PC (Frametop's build of Vibepollo), Frametop sends the PC's KDE layout as your panels sit around you: the PC's **VR layout** (#19, decided in #9). When Frametop lets go, the PC puts your own **desk layout** back. The terms are in [GLOSSARY.md](../GLOSSARY.md). This page is the topic page for [remote-displays.md](remote-displays.md)'s "A KDE PC's layout follows VR"; the PC's monitor plan it builds on is in that page's "A PC's monitors".

The layout comes from the KDE layout rule (`layout/kde_layout.py`) over the PC's real monitors and Frametop's virtual monitors there, centred on the panel of its primary monitor, with the joins between its panels as their snap points, in KDE's logical units, rounded up as KDE rounds them (`layout/ft_pclayout.py`).

## The wire format

The route is `POST /api/frametop/layout` on the Web UI port, with the token Frametop already has for its monitors (nothing needs signing in again):

```
{"real_monitors": BOOL, "monitors": {ID: {"x", "y"}}, "virtual": {CLIENT: {"x", "y"}},
 "off": [ID], "seq": N, "boot": BOOT, "anchor": {"id": ID, "x", "y"}, "primary": ID|CLIENT,
 "hidden": [ID], "virtual_off": [CLIENT]}
```

- **Places** are final, in one frame, anchored on a real monitor. `"anchor"` names it and its place in the frame: with the switch on, the PC's primary monitor at its place in the VR layout; off, the desk's primary at its desk place. The PC writes, checks and recomposes every place at the anchor's live place plus its difference from it. When KDE moves the whole desktop to keep its top left at 0,0 (a virtual monitor above the top real one has a negative y with the switch off), live places and the layout's never mix. Virtual monitors go by their panel's paired client.
- **`seq` and `boot`.** Each send is numbered on the Frame's monotonic clock, with `boot`, the Frame's boot id. The PC never takes an older one over a newer one. It counts afresh at each connect and session end, and from a new boot, so a clock that stepped back never leaves every later layout stale.
- **`primary`** is the centre panel's monitor, or while it's hidden the monitor of the joined panel standing in for it (a monitor's id or a virtual monitor's client). The PC makes it KDE's primary and checks it; its own comes back with the desk layout.
- **`hidden`** names the monitors that are off for hidden panels; **`virtual_off`** the virtual monitors put away (see "Hiding a panel").
- **The answer's `layout`** says `written`, `pending` (kept for the next connect) or `stale` (older than one it took). Frametop logs a `stale` answer. A monitor shown again that the plan turns on but the PC can't place yet answers 503 without taking the `seq`, so Frametop's retry of the same send is written.

`GET /api/frametop/monitors` gives what Frametop needs for the sizes: each monitor's `position`, its `wish` (the plan as the PC resolved it), the recorded desk layout (`desk`), Frametop's `virtual_outputs`, and `frametop_clients` (each client's output and last scale, and the PC's scale setting for its virtual monitors). `/api/clients/display-layout` is left alone.

### Sizes

- **Real monitors** are the size the PC's plan makes them: the answer's `wish`, resolved, even while a monitor is still in its desk mode waiting for the plan's first stream. A size the plan refused isn't in it. Without a wish, a monitor is the size it is on the PC now.
- **A virtual monitor** takes its output's live mode, rotation and scale: the GET's `virtual_outputs` entry for the output `frametop_clients` gives its client. While the PC hasn't made it yet, it takes its stream's launch size at the scale the PC will give it. A layout sent with one not made yet goes again once the PC has made it (`ft-layout remote pc-refresh NAME`, 30 s at most).
- **A virtual monitor started over at another size** (its size or mode, or a route's own size) leaves its old output live until the new stream makes it. Its layout goes again once the PC's output or its mode has changed (`pc-refresh --resized`).
- **A panel that isn't placed yet** leaves its monitor as it is: neither placed nor off.
- **A PC with no real monitor** (KDE read fine with only virtual outputs) records a desk with none (`desk_no_real_monitor` in its store, so a restart keeps it as that), and its virtual monitors go as the rule lays them out, a virtual output anchoring them, whatever the switch. A desktop that can't be read is still refused, for Frametop's retry.

### Where Frametop asks

Every call to the PC goes where its streams go, as ft-stream picks the address (`ft_hostmonitors.reach`, the same rule as `stream/ft-stream.cpp`'s `Route`). On route `network` that's the host's own address. Otherwise it's the first direct address that answers within a second (its Steam Link dongle on the Frame's hotspot), else its own on route `auto`. On route `dongle` with the dongle down, nothing is sent, and no stream goes then either. The token and pin are the host's own address's either way. Which address answered is kept 10 s within one ft-layout. The monitor plan's calls go the same way.

## The lifecycle

### When Frametop sends it

It goes out once the panels are placed, after their streams start, so no stream waits on the PC:

- on connect, disconnect and remove, a profile or the desktop starting, and a size or switch change;
- when one of the PC's display panels lands after a move: a drag, a throw, a carry, Move All Windows, pinning it to your head, In the Room or On Dashboard, a swap, a resize sliding its joined neighbours, a tilt, or a join broken when a hidden panel is shown again. ft-screens runs `ft-layout remote pc-layout N...` for those panels' PCs, as it arranges the Frame's own screens after a move;
- when one of the PC's monitor streams goes live (a `display:ID` one or a virtual monitor's). ft-screens queues `ft-layout remote pc-layout N...` for it (`screens/pclayoutqueue.h`), and panels that go live within a second of each other share one send. That send asks the PC afresh, so it sizes virtual monitors from their live outputs. It covers a PC that slept through the headset-on sends and whose streams came up on a retry, and a stream back at another resolution. Each send also tells ft-screens the PC's centre panel (see "A PC's centre panel in VR").

With the headset back on, it also goes before the streams start, from the panels' places ft-screens kept or the layout file has. The PC keeps it for the connect they make. Each PC's GET waits 1 s at most and its POST 5 s, with no retry when it's busy, so one asleep or stalling doesn't hold every PC's streams up, and the layout goes again, a whole send, once they're placed. The whole of that (`ft-layout remote away on|off`) holds the hide and show lock (`ft_layout.shown_state`), so a hide or show made meanwhile waits for it and goes from what it left.

One ft-layout sends at a time. A drop's `pc-layout`, and `pc-refresh`, read their PCs' settings and send under the hide and show lock, so a switch turned meanwhile goes wholly before or after, never with older settings and a newer seq. The PC takes the layout and the plan on a worker of their own, in the order they came, so launches never wait behind them; `GET /api/frametop/monitors` has its own too, and while a write holds the PC's monitors (its readback can take 8 to 16 s) it answers from the state last read, under a minute old (`"snapshot": true`). It writes the layout inside the same write boundary as making a virtual monitor (the display mutation lease, waited for up to 10 s), so one sent while a virtual monitor is being made is applied after it. If it's still busy after that, it answers 503 and Frametop asks once more a second later. Its write, check and rollback have one 16 s budget, and Frametop's request waits 35 s, longer than the PC's own wait. The plan's writes (`POST /api/frametop/monitors` and the PC's recheck after a stream ends) go inside the same write boundary, so none interleaves with a virtual monitor being made. A stream's teardown never waits for a layout write: it tells the PC how it ended and lets go of its hold without the PC's lock, which takes both in once the write is done.

### The desk layout and the VR layout

The PC records your desk layout at Frametop's connect, before anything changes. It writes the VR layout as given while that layout is in force, and keeps one that comes earlier for Frametop's next connect (for two minutes at most), written once it has recorded your desk layout. A layout the PC couldn't write is refused and doesn't happen later. Its places and off list go as one write, checked after (up to KDE moving the whole desktop to keep it at 0,0).

The PC works out the whole desktop a layout makes, every active output in its frame, from the layout, the recorded desk layout and the monitors as they are. With the switch on, the outputs it names go where it says, and every other active output stays where it is. With it off, the real monitors are left alone, except those a VR layout had moved, which go back to their desk places (a monitor moved by hand in KDE's settings stays where it was put). With no real monitor placed (the switch on, and only virtual monitors' panels), the layout goes beside the primary monitor, which the desktop keeps on. That whole desktop is what's written, checked after, and recomposed when a virtual monitor is made or released. A write that doesn't check out puts the whole desktop back as it was before it.

### When the desk layout comes back

The desk layout comes back when Frametop lets go, and the virtual monitors go with it. Its readback checks each monitor on or off as recorded, its mode, scale and rotation, its place relative to the others, its priority order, and the recorded primary as KDE's primary.

- **At once**, when Frametop's last stream ended on purpose, but for a 5 s window for a stream to come back (Vibepollo's `relaunch_window`): a launch in it carries the session on, its monitor kept. A panel says so with its stream's "Disconnect Monitor" when ft-screens stops it because its panel goes: the headset off, the panel disconnected, put away or removed. ft-screens tells ft-stream `quit end` then, and plain `quit` for a stream that starts over (new settings, a resize, or `remote N stop again` for a host's or a route's). A stream that starts over, or moves to a direct address, says nothing, so the PC keeps its virtual monitor for the launch that follows (`stream/hostrelease.h`); the window covers an older ft-stream that said it on every exit. Only the last client's word says Frametop is going. Until then each one goes on its own, the session carrying on.
- **15 s after the Frame's last packet**, when the last stream was lost, killed without a word, or ended unexplained. The grace counts from that stream's client's last packet, so a returning Frame keeps the whole 15 s to resume (user story 21: the desk is back about 3 s after it starts). A client that said it was going doesn't decide for the rest: its clean or unexplained end leaves another client's launch, one that never streamed, to the grace.

## The display-control switch

`real_monitors` is the host's "Let Frametop control NAME's displays" switch (`ft_hostmonitors.controls`).

- **On (`true`).** Every real monitor goes where its panel is, and a monitor with no connected panel here is off in the VR layout. The places start at 0,0.
- **Off (`false`).** The real monitors stay on their desk places, and Frametop places only its virtual monitors (`ft_pclayout.anchored_rects`). Each one goes against the monitor it's on or beside in VR, at that monitor's place in the desk layout the PC recorded (the GET's `desk`, never where a VR layout or a released plan left it). It goes at its snap point there (a row above or below one as a whole, as the rule lays it out), past any monitor in the way (a row moving as one), so the desktop touches with no gaps. A row with one of the PC's real monitors in it goes by that monitor's desk place, both ways. Each virtual monitor in it shares an edge with another monitor, not only a corner. That layout goes even with no virtual monitor: it's what tells the PC its real monitors are its own again, and a real monitor Frametop had moved or turned off goes back to its desk place.

## Hiding a panel

On a KDE PC (its Vibepollo answered from KScreen; ft-layout keeps that as the host's `backend`), a panel you hide puts its monitor away (#23, `ft_hostmonitors.put_away`). That applies to a real monitor's panel with the switch on, and to any virtual monitor's. On Hyprland, Windows or a PC not known yet, hiding only hides the panel, and its stream goes on slowly.

- **Hiding.** Its joined row closes up in VR first, then its stream stops, and the PC's plan and VR layout turn the monitor off and close the rest up. Hiding sends the layout that names a monitor hidden before the plan that turns it off. Its place stays in the layout file meanwhile, so the joined panel nearest it (centre to centre, one in its row first, the same measure as VR's) can stand in as the centre if it was the centre panel.
- **A virtual monitor put away** is named in `virtual_off` (whatever the switch), so the PC turns its output off while it has one, and the monitors closing up over its place never land on it. Its stream's "Disconnect Monitor" has the PC release it as any client's while another of Frametop's streams goes on, and the session and its desk record carry on.
- **Showing it again.** The plan turns the monitor back on, and a layout takes it off the VR layout's off list (else the PC refuses its stream, 409). That first layout waits only a second for the PC's GET and five for its POST, with no retry, because the layout after the panel is back has it again. Once the PC says the monitor is on, its stream starts and its panel comes back where it was. A PC with no stream holding its plan (its `streams` 0) isn't waited for: the plan applies only under a stream, and the display launch of a monitor the plan turns on holds it first, so the stream starts at once and turns it on. If the monitor isn't on within a few seconds, the panel is hidden again and its monitor off, and showing it again starts over. Each monitor goes by itself, so with `show all` an unplugged one holds back only its own panel. ft-screens keeps the panel's place this run, its join too, or a profile or the desktop's start gave it with `park`. Its row opens back out once its picture is up, and the layout follows.
- **Nothing starts a put-away panel's stream meanwhile**: not a profile, the desktop starting, the headset back on, or connecting it. Each of those keeps its place as a ghost in ft-screens (`park N ... keep`: one ft-screens has this run stays, always as a hidden panel's ghost, `screens/parkkeep.h`).
- **The switch and hidden panels.** Turning the switch off starts a hidden real monitor's stream once the PC has put it back on (it's the PC's own again), and turning it on stops it. With every real monitor's panel hidden, turning the switch off puts them back on at their desk places in the PC's same write (the desk record frames it). With the switch off, a hidden real monitor's panel stays laid out as if shown, its stream going on slowly.
- **Every real monitor's panel hidden while a virtual monitor streams**: the plan turns them all off and the PC keeps them off, the virtual one keeping its desktop on. With no real monitor's panel at all, the PC keeps one on.
- Desktopless mode's hiding (`"hidden": "desktopless"`) puts no monitor away, since the PC's windows float from them.
- Hides, shows, the headset going off or coming back, and a profile's or the desktop's start go one at a time (`ft_layout.shown_state`).

## The glow for a PC's panel

Dragging one of a KDE PC's display panels above or below another lights the snap point the PC's KDE layout will use, as a desktop screen's does on the Frame's ([design-controls.md](design-controls.md), "Edge snapping"). ft-screens asks `ft-layout remote pc-spot N POSE [TO REL POINT] [broken M...] [curve R] [gen G]`, with `kde-spot`'s arguments, and gets `kdespot N TO above|below POINT gen G` or `kdespot N none gen G` back. The answer is the PC's layout rule run with the panel where it would drop, centred on the PC's primary monitor's panel. With the switch off it's where the POST would put the virtual monitor: against the desk layout and past a monitor in the way, on the monitor whose edge it's on there, at the snap point it's at there. The PC's monitors are asked once per drag (kept 10 s) and in under a second, within ft-screens' 1.5 s before it asks again. There's no glow for a PC that isn't KDE or doesn't answer, for a real monitor's panel with the switch off (that monitor won't move), or when the monitor it would be on has no shown panel here (a real one without a panel, or a hidden one).

## A PC's centre panel in VR

Each time ft-layout sends a PC's layout (#50), it tells ft-screens which of the PC's display panels is its centre panel and which panels are the PC's. The centre panel is the panel of the monitor `GET /api/frametop/monitors` marks primary: the desk layout's while the PC has recorded one, so a primary monitor turned off while its panel's hidden stays the centre (#23). The word is `centre PC C M...` on ft-screens' socket:

- `PC` is ft-layout's one name for the PC (`ft_layout.pc_key`: from the PC's name, never its displays);
- `C` and `M...` are screen numbers, with `none` for C when the primary has no connected panel here (`ft_pclayout.centre_panel`, `ft_layout.pc_centre_word`).

It does this for any PC of Frametop's Vibepollo, KDE or not, since the answer names the primary either way.

With no panel of the PC's primary here (only virtual monitors' panels on a PC, say), the PC's wall is read from Screen 1's pose (`ft-screens`' `get 1`, else straight ahead: `ft_pclayout.AHEAD`): the seam behind it, and the panel nearest it leading. So the order of the panels in the layout file never changes the order KDE gets. A swap or a resize's slide among those panels then goes out from that panel, which stays still, instead of Screen 1 (`screens/centrepanel.h`, `CentrePanelsFor` in `screens/vrjoins.cpp`).

Each word lists all the PC's display panels. A panel left out (set to another app with `remote set ID app=APP`, or removed) isn't the PC's any more. The PC's last panel going gets `centre PC keep` and no layout, and a centre panel left out leaves the PC's centre unknown. A PC that doesn't answer (asleep) gets `keep` for C: ft-screens keeps the centre it had while the PC's panels are the same (changed, it's unknown, `none` included). When one of its monitor streams goes live, the layout sent then tells it again. A panel stopped and made again at its number (a route change, new settings) keeps its PC and centre. `ft-layout remote pc-centre N...`, which asks the PC and tells only the centre, is still there for an older ft-screens.
