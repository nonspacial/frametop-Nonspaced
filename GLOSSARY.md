# Frametop

A VR desktop for the Steam Frame: the Frame's own KDE desktop and a PC's desktop, shown as screens floating around the wearer.

## Screens and monitors

**Panel**:
Any screen floating in VR: a Frame desktop screen, a real monitor, a virtual monitor, or a floating window.
_Avoid_: overlay, VR screen

**Real monitor**:
A physical monitor plugged into the PC.
_Avoid_: physical display, host display

**Virtual monitor**:
A PC monitor that exists only for Frametop, made by Vibepollo while Frametop streams it ("Virtual" in Frametop's menu).
_Avoid_: Remote Monitor (Vibepollo's internal name), fake display, virtual display

**KDE layout**:
Where each monitor sits in a KDE desktop's display settings, on the PC or on the Frame.
_Avoid_: monitor arrangement, display topology

**Desk layout**:
The PC's own KDE layout, as the user set it, in force whenever Frametop isn't streaming the PC to a worn headset.
_Avoid_: physical layout, original layout, baseline

**VR layout**:
The KDE layout while Frametop streams to a worn headset, made from where the panels sit in VR; real monitors follow their panels too.
_Avoid_: composed layout, Frametop layout

**Centre panel**:
The panel the layout is centred on: the PC's primary monitor, or Screen 1 when there is no primary (the Frame's desktop, or a PC streaming only virtual monitors).
_Avoid_: main screen, anchor

**Centre row**:
The row the centre panel is in; it never tilts, and rows above and below it hinge on the edge nearest it.
_Avoid_: middle row, main row

**Joined**:
Two panels whose edges are snapped together in VR; a row of joined panels closes up and opens out as one.
_Avoid_: touching, adjacent, connected

**Snap point**:
Where a monitor meets its neighbour in the KDE layout: the neighbour's left edge, centre or right edge (above or below), or top edge, centre or bottom edge (beside).
_Avoid_: alignment, anchor

**Put away**:
What hiding a panel does to its monitor on a KDE PC: its stream stops and the monitor goes off in the VR layout (a real monitor with "Let Frametop control ... displays" on, or any virtual monitor, which the PC lets go); showing the panel brings both back where they were.
_Avoid_: disabled, removed, hidden monitor

**Stand-in**:
The joined panel nearest the hidden centre panel, centre to centre, one in its own row first: it is the KDE layout's primary until the centre panel is shown again.
_Avoid_: new centre, fallback, replacement

**Parked panel**:
A hidden panel whose monitor is put away, kept in VR where it was last shown with no width (a "ghost" in ft-screens' code), so its row closes up round it and it comes back to the same place and joins.
_Avoid_: placeholder, phantom

## Controllers

**Touch modifier**:
Shift, Ctrl or Alt, held for as long as a thumb rests on the right controller's A, B or X, on the Frametop panel the right laser is on.
_Avoid_: touch key, capacitive modifier, soft modifier

**Move-all**:
Moving every panel at once, as Move All Windows does: armed while a thumb rests on the right controller's Y, held by either trigger on a panel.
_Avoid_: grab-all, move everything

**Tinted beam**:
The thin coloured beam Frametop draws over SteamVR's laser while a touch modifier or move-all is touched: yellow for Shift, green for Ctrl, orange for Alt, fuchsia for move-all.
_Avoid_: coloured laser, laser colour, tint
