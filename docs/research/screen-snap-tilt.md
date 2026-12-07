# Research: how one screen is moved, snapped, tilted and curved (Frametop vs WayVR)

Wayfinder research for issue #3 (map #1). It feeds the grilling ticket #6 (edge snapping and the opposed-corner tilt).

Sources, read on 2026-12-07:

- Frametop: this repo, branch `nonspaced` at `211173a7`. The upstream branches `dee-337-snap-tilt-zero`, `dee-windows-layout` and `lazy-susan` are already merged into it.
- WayVR: the local fork at `/mnt/vdo_storage/Projects/WayVR Modifications`, branch `openvr-focus-diag` at `96237ed4`. Its paths below start with "WayVR".

Everything below was read in the code unless it is marked **inferred**. Line numbers are for these commits.

## Short answer

- **Neither app snaps a screen to another screen.** Frametop has two snaps. Roll snaps level within 2.5 degrees. Dashboard tiles drop into a grid, but loose screens in the room are not tiles. WayVR can round a panel's pitch and roll to a step (`snap_angle_deg`), and the step is off by default. Nothing in either app compares a dragged panel's edges with a neighbour's.
- **Frametop has no dedicated pitch (X-axis tilt) control.** A controller carry is rigid, so you pitch a screen by turning your wrist, and it pivots about the controller. The 3D mouse's right-drag tilts about the grab point on the bar, which is the bottom edge's middle with the default bar. A hand-ray carry keeps the screen facing your head. The two-hand turn pivots about the screen's centre. The only explicit rotation control is Rotate (roll about the screen's centre), and a click on it levels the screen.
- **WayVR keeps a grabbed panel facing your head.** Each frame it re-points the panel at the head about the panel's own centre (`realign`). Holding the "unrestricted movement" modifier switches to a rigid controller follow. There is no tilt control or pivot choice either.
- **Curve** works the same way in both apps at the OpenVR level: `SetOverlayCurvature` bends the panel into an upright cylinder toward the viewer. The middle stays where the flat panel was, and the corners come forward. The apps store it differently. Frametop keeps a radius in metres (the head distance, or one set by hand). WayVR keeps a fraction of a full cylinder (default 0.15).
- **The pieces a snap and a pivot tilt would need mostly exist in Frametop.** World corners come from `OnSurface`. Each tick, `UpdateBandRoom` finds every panel's neighbours. Every move path ends in `SetAbsolute`. Pose math in `posemath.h` already turns a panel about one of its own points (`FaceAbout`, `LevelledPose`). The tiles' `tilecurve.h` already leans the rows above and below the centre row in from the centre row's edges. That is the same "hinge at the shared edge" idea, for tiles.

## 1. Frametop

### Where a screen is grabbed and moved

Every screen is an OpenVR overlay that ft-screens places itself with `SetOverlayTransformAbsolute`. The overlay's pose is the screen's centre (`Screen::pose`, `screens/vrpanel.h:119`; `SetAbsolute`, `screens/vr.cpp:1127`). Its controls are placed again on every move (`PlaceChrome`). Because OpenVR has no overlay-relative transforms, each move goes through `SetAbsolute` (docs/design.md, "Placing and sizing").

Ways to move one screen:

| Path | Code | How the pose follows the input |
| --- | --- | --- |
| Grab bar, controller laser | `StartDrag` (`screens/vr.cpp:1887`), `UpdateDrag` Move branch (`screens/vr.cpp:2547`) | Rigid: `p = devicePose * dragRel`, with `dragRel` taken at the press. A press on the bar waits 500 ms, or until the laser moves 2 cm or turns 4 degrees, before the move starts (`screens/vrbarhold.cpp`, docs/design-controls.md). |
| Grab bar, 3D mouse | Same `UpdateDrag`. The virtual controller is ft-pointer's driver. | Rigid to the virtual controller. A right-drag while dragging tilts (see below). |
| Grab bar, hand ray | `UpdateDrag` with `dragFacing` (set when `HandRay(dev)`, `screens/vr.cpp:1909`) | The ray places it. It is turned to face the head (`FacingPose(at, head) * dragTurn`), so the wrist doesn't tilt it. |
| Hand pinch on the bar or border | `handinput::CarryPose` (`screens/handinput.cpp:370`), applied at `screens/vr.cpp:5771-5800` | The grab point follows the pinch. The panel keeps the turn it had from facing the head. With `grabRotate` on, the wrist's turn is added on top, and roll snaps level within 2.5 degrees. |
| Two hands (one ray, the other pinch) | `screens/vrturn.cpp`, pointer helper `twohand.h` | Turns about the panel's own centre. Twisting both wrists pitches it. |
| Meta+A carry (3D mouse, keyboard steering) | `screens/vrcarry.cpp`, `UpdateToggleCarry` (`screens/vr.cpp:2420`) | Carried on the cursor ray. Space levels it about the held point (`LevelledPose`, `screens/vr.cpp:2517`) or turns it to face you. |
| Move All Windows (bar menu row) | `screens/vrlayoutgrab.cpp`, `screens/layoutgrab.h` | Every panel moves as one in a level frame. Nothing tilts. |
| Scroll while dragging | `Push` (`screens/vr.cpp:2611`) | 8% a notch along the line from the head, from 0.3 m to 10 m. |

On release, `EndDrag` calls `FitCurve`, and `FinishDrag` handles pins, docking and tile drops. For a desktop screen it then calls `ArrangeDesktopSoon()` (`screens/vr.cpp:2132-2170`). That calls ft-layout about half a second later to give KWin positions that match the screens' new places (`arrangement()`, `layout/ft_layout.py:2221`). It sorts the screens into columns by yaw and orders each column by pitch.

### What snapping exists

- **Roll to level:** `kRollSnap = 2.5` degrees (`screens/vrpanel.h:71`). `ApplyRoll` takes off the remaining tilt when it is under that (`screens/vr.cpp:1783`). A click on Rotate levels the screen where it is, about its centre (`LevelScreen`, `posemath::LevelRoll`; upstream DEE-337 `e9e458c9`, `cee3b759`). Hand carries snap roll the same way (`rollSnap`, `screens/handinput.h:395`).
- **Dashboard tiles:** a tile dropped on the dashboard goes into the column grid (`TileDrop`, `screens/vrtiles.cpp:658`, with `screens/tiledrop.h` and `screens/tilegrid.h`; docs/design-tiles.md). That only applies to panels anchored to the dashboard. A screen in the room is not a tile.
- **Edges, other screens, a grid in the room:** none. A search for `snap` in `screens/`, `layout/` and `float/` finds only roll, the tiles and unrelated uses.
- **Neighbour awareness that already exists:** each tick, `UpdateBandRoom` (`screens/vrbandroom.cpp`, called from `UpdateControls`, `screens/vr.cpp:1661`) projects every other shown panel's outline onto each panel's surface along lines from the head (`screens/bandfootprint.h`). It also decides which panel is in front (`bandclear::Behind`). It uses this only to size the resize bands and the bar's hit area. `bandclear::Facing` (`screens/vrresizeboth.cpp`) pairs two panels' facing edges for the two-panel resize. Edges count as facing when they run within 60 degrees of each other and the laser meets both surfaces within 3 cm. These are the nearest things to edge matching in the code.

### How tilt and curve are applied, and around which pivot

Frametop's words: **roll** is a turn about the screen's own front axis (Z). **Pitch**, the user's "tilt on X", is the vertical part of `face` (yaw, pitch) in the layout (`layout/ft_layout.py:42-75`, `layout/layout_geometry.py`).

| Control | Axis | Pivot |
| --- | --- | --- |
| Controller carry (wrist) | any | The controller. `p = d * dragRel` is rigid, so turning the wrist swings the screen about the controller. |
| 3D mouse right-drag while dragging | yaw about vertical, pitch about the view's horizontal axis | The grab point on the bar, the cursor's point (`TiltAbout(pivot, ...)`, `pointer/helper/devpose.h:23`; `pointer/helper/ft-pointer.cpp:75-86, 4339-4346`). With the default bottom bar that is just under the bottom edge's middle. For a top bar it is just over the top edge's middle (**inferred**: follows from the pivot being the grab point). |
| Hand ray carry | none. It faces the head. | n/a |
| Hand pinch, one hand | the wrist's turn on top of facing | Near the pinch point. `CarryAnchor` blends between the grab point and the centre. |
| Two-hand turn | all, pitch from wrist twist | The panel's centre (`screens/vrturn.cpp`) |
| Rotate (menu row, held) | roll | The centre (`ApplyRoll`, `RollLever`) |
| Rotate (click), Space in a Meta+A carry | removes roll | The centre, or the held point for Space |
| Corner resize of a floating panel | turns back to face the head | The kept corner (`FaceAfterResize`, `posemath::FaceAbout`; DEE-336 `76fbe47e`) |
| Layout presets (`ft-layout apply`) | pitch per row | The eye. Curved rows are each pitched to face you (`layout_geometry.place`). |

**Curve.** `ApplyCurve` (`screens/vr.cpp:604`) sets `SetOverlayCurvature(width / (2π r))`. OpenVR bends the overlay into a cylinder around the panel's local Y axis, toward its front. The centre line stays where the flat panel was, and the cylinder's axis is at local `(0, *, r)` (`OnSurface`, `screens/vr.cpp:817`; `posemath::OnPanel`). So a curved screen can bend only one way, left to right. docs/design-tiles.md notes the same: "a SteamVR overlay curves only one way". The radius is the head's distance when Curved is turned on or a move ends (`ToggleCurve`, `FitCurve`). A radius set by hand (`curveSet`, 0.25 to 20 m, Curve Radius slider, `ft-layout curve-radius`) overrides it. Without a hand-set radius, `CapCurve` limits the arc to 100 degrees (150 degrees for an ultrawide). Curving never moves the pose. The corners come toward you by the sagitta `r(1 − cos(w/2r))`. docs/design.md gives an example: a 3.57 m wide screen at a 2 m radius has corners about 75 cm closer. A curved screen's centre therefore sits behind the line through its corners.

### How a tilted screen's edges sit against its neighbours

Nothing keeps them together. Each screen's pose is independent. No adjacency or neighbour link is stored for screens in the room. The tiles have one (`tilegrid.h`), but only on the dashboard. A tilt by any of the means above moves the edges wherever that pivot sends them.

Worked case (computed from the geometry above, not measured): take a 1.5 m wide 16:9 screen (0.84 m tall) under another screen and pitch it 15 degrees toward your eyes about its centre. Its top edge goes back about 0.42 × sin 15° ≈ 11 cm and down 0.42 × (1 − cos 15°) ≈ 1.4 cm, so it goes behind the bottom of the screen above. Its bottom edge comes forward by the same 11 cm. This is the user's complaint in #6: "you lose the bottom/top of a screen behind another one".

Two things limit how neighbours can be shown: the resize bands give way to a neighbour (docs/design-controls.md, "Resize bands between panels"), and a panel judged behind another keeps only a thin band. Neither moves a panel.

### Recent upstream decisions worth following

- **DEE-337 (`dee-337-snap-tilt-zero`, merged):** after a controller carry, roll ended up "a degree or two" off. The fix is a click to level, not stronger snapping during the carry. Levelling pivots about the centre and keeps the facing.
- **DEE-336 (`dee-windows-layout`, merged):** a floating panel resized by a corner turns back to face the head about the kept corner (`FaceAbout`). It turns only on release and never during the drag, because "a panel turning under the laser feeds back into it" (each frame is one round of a loop whose gain passes 1 for big panels close up). The same risk applies to a live pivot-tilt or snap that changes the pose under the laser.
- **lazy-susan (PR #22, merged):** Meta+Alt+Tab spins the panels round you (`UpdateSpin`, `Turned`). It rotates about the vertical axis only.
- **Tiles' height curve (`screens/tilecurve.h`, `DASH_TILE_HEIGHT_CURVE_M`):** above the centre display's top edge and below its bottom edge, the wall leans toward you, starting from that edge at the slope it had. This is the maintainers' existing answer to "tilt the rows above and below toward me without opening the seam", for tiles. The tiles also place "corners on a sphere" so neighbours' corners meet at the same depth (docs/design-tiles.md).

## 2. WayVR

### Grab and move

`start_grab` (WayVR `wayvr/src/backend/input.rs:817`) stores `offset = pointer.pose⁻¹ * transform`. With one hand on an anchored overlay, the grab takes the whole set (`app.anchor`). A second hand, or `grab_float`, takes the single overlay. `handle_grabbed` (WayVR `wayvr/src/backend/input.rs:920`) runs every frame while the grip is held:

- With the modifier (`click_modifier_right`, "Unrestricted movement" in the grab help, grip+B in its icon): `transform = pointer.pose * offset`. This is rigid like Frametop's controller carry, so the controller is the pivot.
- Without it (the default): only the position follows (`translation = pointer.pose · offset.translation`). Then `realign()` turns the panel to face the head.
- The stick slides the panel along the grab line (`allow_sliding`, default on). Trigger + stick scales it.

`realign` (WayVR `wayvr/src/windowing/window.rs:261`) builds the rotation from `col_z = normalize(panel − hmd)`, so the panel faces the head fully, with an up vector chosen to keep it upright. Pitch therefore follows elevation and pivots about the panel's own origin, its centre. If `snap_angle_deg > 0`, pitch and roll are rounded to multiples of it (yaw is not). The default is 0, so it is off (WayVR `wlx-common/src/config.rs:583`).

On release, the pose is saved relative to its parent (`save_transform`). In this fork, dropping a single screen also queues `SyncKdeLayout` (issue #15, WayVR `wayvr/src/overlays/screen/vr_layout.rs`). That places KDE's virtual screens edge to edge by their VR neighbours, the same job as Frametop's `ArrangeDesktopSoon`.

### Snapping

Only `snap_angle_deg` (orientation). Nothing snaps to edges, other overlays or a grid. A search of `wayvr/src` and `wlx-common` for snap, magnet and neighbour finds nothing else. `vr_layout.rs` matches neighbours, but only for KDE's 2D layout after the drop, never in VR.

### Tilt and curve

- Tilt: none as a control. The panel faces the head about its centre, or the controller turns it rigidly with the modifier.
- Curve: `curvature` is OpenVR's fraction. The default for new overlays is `default_curvature` = 0.15 (WayVR `wlx-common/src/config.rs:601`). Pointing the other hand at a grabbed landscape overlay and scrolling changes it by 0.01 a step, up to 0.5 (WayVR `wayvr/src/backend/input.rs:700-718`). Edit mode has a curve slider. When the overlay's size changes, the fraction is rescaled (WayVR `wayvr/src/overlays/wayvr.rs:274-296`). On OpenVR it calls `set_curvature` (same cylinder as Frametop). On OpenXR it builds a cylinder layer whose pose is pushed `radius` along +Z, so the arc's middle stays at the panel's origin (WayVR `wayvr/src/backend/openxr/overlay.rs:137-150`). Hit tests use `raycast_cylinder` (WayVR `wayvr/src/backend/input.rs:1129`).

## 3. Shared and different

| | Frametop | WayVR |
| --- | --- | --- |
| Grab | Grab bar (hold 500 ms, or tap for the menu), any laser, hands | Grip anywhere on the overlay |
| Default orientation while carried | Controller: rigid. Hand ray: faces the head. Pinch: keeps its turn from facing. | Faces the head (`realign`). Rigid with the modifier. |
| Pitch pivot | Controller, the bar's grab point (3D mouse), or the centre (two hands) | Centre (auto-facing), or the controller (modifier) |
| Roll | Rotate knob about the centre, 2.5° level snap, click to level | Free with the modifier. Optional step snap, off by default. |
| Edge or neighbour snap | None | None |
| Curve unit | Radius in metres (auto = head distance, or set by hand) | Fraction of a cylinder (default 0.15) |
| Curve geometry | OpenVR cylinder toward the front, middle fixed | Same on OpenVR. The OpenXR cylinder is offset to match. |
| Whole-set move | Move All Windows, Meta+A carry-all | Grab an anchored overlay (moves the anchor) |
| KDE follows VR after a drop | `ArrangeDesktopSoon` → `ft-layout` arrangement | `SyncKdeLayout` (#15, this fork) |

Shared: OpenVR absolute overlays, poses as centre plus rotation, the same curvature model, and KDE re-arranged after a drop. Different: Frametop's default carry is rigid, while WayVR's faces the head. Frametop has a roll control, and WayVR has none. The curve units differ. Neither has edge snapping, a pitch control or a pivot choice.

## 4. What edge-to-edge snapping would need (Frametop)

### Geometry already available

- **A screen's corners in world space:** `Mul(pose, OnSurface(s, ±s.metres/2, ±s.heightMetres()/2, 0))`. This is exact for flat and curved screens: `u` is the arc length, and the corner sits forward of the centre line by the sagitta. Pinned screens get their pose from `ScreenPose`. `layout_geometry.surface_point` is the Python twin.
- **Edge midpoints and points along a curved edge:** the same `OnSurface` call with `u` between the corners. `bandfootprint::Project` already samples four points per edge when a panel is curved.
- **Neighbours each tick:** `UpdateBandRoom` already loops over every pair of shown panels. It puts each one's outline onto the other's surface along head lines, and decides which is behind. That gives an apparent snap: it measures how far the edges look apart from the eye.
- **Which panels can snap:** room panels only. Pinned screens (`s.pinned != kNone`) and dashboard tiles have their own placement and should be skipped. `CarryAllHas` and `layoutHeld` mark panels another carry is moving.

### Where a snap would be computed

All one-screen moves end in `SetAbsolute(s, p)`. The cleanest hook (**inferred**, a design suggestion) is a pure `SnapPose(s, index, &p)` called just before that in:

1. `UpdateDrag`'s Move branch (`screens/vr.cpp:2551-2562`), which covers controllers, the 3D mouse and hand rays;
2. the hand pinch carry (`screens/vr.cpp:5799`);
3. `UpdateToggleCarry` (Meta+A);
4. `vrturn.cpp`'s move, if a two-hand turn should snap.

`dragRel` should not be changed by the snap. The raw pose then keeps following the hand, so the screen holds at the snapped place while the raw pose is within range and lets go once it leaves. That gives magnet behaviour with no extra state, and an override while dragging can simply skip the call. Putting it in `SetAbsolute` itself would also catch spins, animations, resets and profile places, which shouldn't snap.

The pure math fits a header like `bandclear.h` or `tilecurve.h`, with a test under `screens/tests/` as the repo does for `posemath`, `bandclear` and `tilecurve`.

Two ways to measure the distance, which #6 has to choose between:

- **In 3D:** the moving panel's corner pair against the neighbour's facing corner pair, for example its left edge's two corners against the neighbour's right edge's two corners. The snap moves (and, for flush, turns) the panel so they meet. This gives a real hinge line, which the opposed-corner tilt needs.
- **As seen (angular):** the footprint distance on the surface, as `UpdateBandRoom` measures it. That suits screens at different depths that should only look flush.

"Horizontal first, then vertical": solve the side-by-side snap first (left/right edges, matching heights or tops), then the stacked snap (top/bottom edges). Each is a translation along the neighbour's surface. **Inferred:** keep the dragged screen's own yaw and pitch unless "flush" also means matching the neighbour's yaw, as the arc preset's hinged chain does (`layout_geometry.chain`).

After the drop, nothing else is needed for KDE. `ArrangeDesktopSoon` already rebuilds KWin's positions from the screens' places. Exact snaps should make its column grouping (`arrangement()`: same column when centres are closer sideways than half the narrower screen) clear-cut. Issue #2's research owns that path.

## 5. Moving the tilt pivot to the opposed edge

### What it takes

A pitch by angle θ about a panel-local hinge point `H = (0, ±h/2, z_h)` is

```
P' = P · T(H) · Rx(θ) · T(−H)
```

This has the same form as `ApplyRoll` (`Mul(base, RollZ(rad))`) and `LevelledPose(p, pivotLocal, …)`. `posemath.h` has `RollZ`. It needs an `RotX` next to it and a "turn about a local point" helper, the generalised form of what `LevelledPose` and `FaceAbout` each do.

- **Choosing the edge:** compare the screen's centre height with "centre" (#6 decides which). Below it, the hinge is the top edge (`+h/2`), so the bottom swings toward you. Above it, the hinge is the bottom edge (`−h/2`), so the top swings toward you. Candidates for "centre": the live eye height (`DevicePose(Hmd)`), the eye height at the last arrangement (`arrangedfrom::Frame::at`, `screens/arrangedfrom.h`, steady while you move), or the middle row of the layout. A screen near centre needs a dead band or a fixed rule, so its hinge doesn't flip mid-tilt (**inferred**).
- **Controlling it:** today no control sets pitch alone. Options visible in the code (**inferred** as design choices): a menu row like Rotate that turns pitch from the laser's vertical movement (`RollLever`/`ApplyRoll` style, with a level snap and a click to reset like DEE-337); or changing the 3D mouse's tilt pivot (`TiltAbout`'s `pivot`, now the grab point) to the opposed edge. A rigid controller carry can't keep a hinge, because the wrist sets the whole pose. A hinge-respecting carry would need to split pitch out of the controller's turn, like `dragFacing` does for hand rays.
- **During a drag:** DEE-336 shows that a pose turning under the laser can feed back. A pitch control driven by laser angle about a fixed hinge (like the Rotate knob) avoids that, because the hinge doesn't move. Applying a hinge correction to the carry itself every frame might not (**inferred**).
- **Profiles:** no format change. The layout stores centre plus `face` (yaw, pitch) plus roll (`place N x y z yaw pitch roll`, `screens/vrcommand.cpp:419`). A hinge tilt just produces a different centre and pitch.

### With curved screens

A curved screen's top and bottom edges are arcs, not lines. The corners sit `s = r(1 − cos(w/2r))` in front of the edge's middle. A hinge axis has to be a straight line, so there are two choices:

- **Through the two corners** (the chord, `z_h = s`), as #6 words it. The corners stay put and stay touching a neighbour's corners. The edge's middle swings about the chord, `s·sin θ` up or down and `s(1 − cos θ)` in depth. Example (computed): w = 1.5 m, r = 2 m gives s ≈ 0.139 m. At θ = 15° the middle of the hinged edge moves about 3.6 cm off the neighbour's edge (and 0.5 cm in depth), a thin wedge between the corners. For a screen below centre tilted toward you, the middle drops away from the screen above.
- **Through the edge's middle** (the tangent, `z_h = 0`): the middle stays and the corners move by the same 3.6 cm the other way, toward the neighbour, so they overlap its corners.

The seam closes exactly only where both screens' arcs are the same curve, which needs the same radius and the same cylinder axis. A pitch tilts the cylinder's axis, and OpenVR can't curve a panel both ways, so a curved tilted screen can't follow an upright curved neighbour's edge along its whole length. The tiles hit the same limit: they keep tiles flat and lean whole rows rather than bending one (`tilecurve.h`, docs/design-tiles.md). A corner hinge with a tolerated wedge is what the overlay can do. The wedge grows with tighter curves and bigger tilts. This also explains why the user finds the problem "even more apparent" when curved: a centre pivot moves the corners as well as the edge's middle, and curved corners already stand forward of the panel's centre.

## Not verified

- The 3D mouse's tilt with a top or side bar (pivot = grab point is read in code, but where that lands for other bar sides was not traced).
- How WayVR's modifier maps to physical buttons on the Frame's controllers (from the grab-help icon only).
- Nothing here was tested in the headset: the task ruled out the Frame, SteamVR and the testbench.
