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
