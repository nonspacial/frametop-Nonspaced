# How VR screen positions become KDE monitor positions (Frametop, Vibepollo, WayVR)

Research for issue #2 (map #1). Read-only. Sources are local checkouts plus KWin's upstream source. Code refs are `file:line` at these commits:

- Frametop `origin/nonspaced` 211173a7
- frametop-vibepollo `nonspaced` 34ff0fd0 (includes the KWin KMS layout fix f36bd188)
- WayVR Modifications `nonspaced` a8715d7b
- KWin `master` 693756ec (invent.kde.org/plasma/kwin, fetched 2026-12-07)

Anything marked **(inferred)** comes from reasoning about the code, not from a test or from reading the live desktop. Nothing here was run against the Frame, the PC's KDE session, SteamVR or Vibepollo.

## Short answer

- Frametop arranges two KDE desktops in two separate ways:
  - **The Frame's own Frametop desktop** (nested KWin, outputs `WL-0`, `WL-1`, ...). `ft-layout` maps VR positions to KWin positions with `kscreen-doctor`, and it handles "above" by stacking screens into columns.
  - **The PC's KDE desktop** (real monitors plus Vibepollo virtual "Remote Monitors"). No VR position ever reaches it. Vibepollo on the PC picks every Remote Monitor's KDE position itself. By default it appends each one to the right of everything else, and it does that again every time a Remote Monitor is created, which happens every time the headset goes back on.
- **The symptom comes from the PC's desktop.** The user's words "next to the real monitors" only make sense there, because the Frame's desktop has no real monitors. A virtual screen placed beside the real ones in VR happens to agree with Vibepollo's "append right" default, so it looks right. A screen placed above or below in VR still gets "append right", and its top edge is put at y = 0 of the layout (`remote_display_topology.cpp:922-928`). If the real monitors don't start at y = 0 it floats to the upper right. Either way it is not above anything, so KWin's direction-based window moves can't reach it from below.
- **The fix has to live in both repos.** Frametop holds the VR positions (`pos`/`face` on each remote display in `frametop-layout.json`). Vibepollo writes the PC's KDE positions and overwrites them on every activation and release. A fix in only one of them is undone by the other.

## 1. Which desktop is which

| Desktop | Outputs | Who places them | Uses VR positions? |
|---|---|---|---|
| Frame, Frametop session (nested `kwin_wayland`, private `XDG_RUNTIME_DIR` ending in `/frametop`) | `WL-0..N` for the desktop screens, plus spare outputs for floating windows | `ft-layout` (`layout/ft_layout.py`) with `kscreen-doctor`, and `ft-floatd` for the spares | Yes: `arrangement()` |
| PC, the user's Plasma session | real monitors (DP-2, HDMI-A-1, ...) and `vibeshine_drm` virtual connectors, one per Frametop "Virtual" panel | Vibepollo's `remote_display_topology` coordinator, applied with `kscreen-doctor` (`private_display.cpp`) | No |
| PC, when WayVR is used instead | real monitors plus KWin `Virtual-<name>` outputs that WayVR creates | WayVR `vr_layout::plan` with `kscreen-doctor` on drop (issue #15 in the WayVR fork) | Yes |

Evidence for the split:

- `nested_env()` finds only the Frametop desktop, by the plasmashell whose runtime dir ends in `/frametop` (`layout/ft_layout.py:2182-2198`). Every `kscreen-doctor` call in `ft_layout` uses that environment.
- Remote panels never trigger the Frame-side arrangement. `ArrangeDesktopSoon()` is only called for `s.Desktop()` screens, and `Desktop()` is `!floating && !remote && !gsapp` (`screens/vrpanel.h:275`, `screens/vr.cpp:2159`, `screens/vrcarry.cpp:108`, `screens/vrlayoutgrab.cpp:41`; `screens/vr.cpp:4511` checks `!s.remote` explicitly).
- A Frametop "Virtual" panel is `app: "monitor"`, which ft-stream launches as Vibepollo's Remote Monitor app id `2147483505` (`stream/host.h:23`, `stream/host.cpp:485`, `layout/ft_layout.py:1655`).
- Nothing in Frametop sends a position to the PC. `grep` finds no caller of `/api/clients/display-layout`. The monitors plan (`layout/ft_hostmonitors.py`) sends only on/off, mode and scale for real monitors (`wishes()`, `plan_body()`).

## 2. Who writes each KDE position, and when

### PC desktop (Vibepollo, repo `frametop-vibepollo`)

| Step | Code | When |
|---|---|---|
| Real monitors' positions read from KDE into the "physical baseline" | `refresh_remote_monitor_baseline` `src/nvhttp.cpp:642-712` (Linux; `node.x/y` from `m_origin_point`, logical size from scale) | Each Remote Monitor activation (`nvhttp.cpp:855-866`) |
| Positions composed | `coordinator_t::compose_locked` `src/remote_display_topology.cpp:893-966` | Each activation (`activate_locked` `:652-687`), release and recompose (`recompose_remaining_locked` `:746`, `reapply_composed_topology` `:279`) |
| Default rule for a virtual monitor: append to the right, y = 0 | `append_right` `:922-928`, used when the client has no saved placement (`:936-939`), when its saved anchor isn't active (`:952-956`), or when anchors form a cycle (`:930-932`) | As above |
| Optional saved rule: left, right, above or below an anchor (a physical monitor or another client), with an alignment and a gap | `place_relative` `:33-61`, stored per client in `remote_display_layout` (`nvhttp.cpp:2467`, `:2617`), set with `PUT /api/clients/display-layout` (`confighttp.cpp:2938-2960`, route `:6616-6617`) or with the Web UI's `DisplayTopologyEditor.vue` | Applied on the next activation (`"applies_on_next_activation": true`) |
| Written to KWin | `remote_apply_composed_topology` `src/platform/linux/private_display.cpp:2022-2318`: `output.NAME.position.X,Y` for **every** output in the composition, real monitors included, shifted so the top-left is 0,0 (`:2143-2148`, `:2216`); outputs not in the composition are disabled (`:2220-2225`) | Same call |
| Real monitors on/off, mode, scale, and putting their old place back | `frametop_monitors_kscreen.cpp:130-170` (`arguments_for` writes `position` from the saved `place`) | Monitors plan from Frametop (`ft_hostmonitors.sync` / `put_back`), only for real monitors, only with the "Let Frametop control ... displays" switch on |
| KWin's own placement of a new connector | KWin `outputconfigurationstore.cpp:75-97` restores a saved setup that matches the whole output set, otherwise `generateConfig` puts unknown outputs at `rightMostPosition` (`:658`, `:753`, `:795`) | At hotplug, then overwritten by Vibepollo's composed positions moments later |
| Pointer/capture geometry (reads the layout, doesn't place) | f36bd188 `src/platform/linux/kmsgrab.cpp` | Capture restarts when an output moves |

### Frame desktop (Frametop, repo `frametop`)

| Step | Code | When |
|---|---|---|
| VR poses to columns | `arrangement()` `layout/ft_layout.py:2221-2251`: yaw, pitch and angular half-width from the head; screens whose centres are closer sideways than half the narrower screen share a column, top to bottom by pitch; wrist-pinned screens go last | Each `ft-layout scale`/`apply`/`use`/`reset`/`pin` |
| Columns to KWin positions | `apply_scales()` `:2293-2355`: columns left to right, each column centred vertically in the tallest (`y = (tallest - ch) // 2`, `:2344`), `kscreen-doctor output.N.position.X,Y` | Same |
| With no head pose (headset off) | keeps KWin's own x order in one row (`:2336-2340`) | Same |
| Triggers | `UpdateArrange()` runs `ft-layout scale` about half a second after a desktop screen is moved, resized, carried, layout-grabbed or recentred (`screens/vr.cpp:2091-2100`, `screens/vrrecentre.cpp:94`); desktop start and profile `use` (`ft_layout.py:2500-2520`); `reset` (`:2541`) | Moves only, not headset on or off |

## 3. Why "3 in a row and 1 above" breaks on the PC

The chain when the headset goes back on:

1. ft-screens sees the headset worn again and runs `ft-layout remote away off` (`screens/remoteaway.h`, `layout/ft_remoteaway.py:49-71` `back()`).
2. `back()` sends the monitors plans, then starts every connected panel's stream. A "Virtual" panel launches a Remote Monitor.
3. When the headset came off, `away()` had stopped those streams (`ft_remoteaway.py:33-46`). On exit, ft-stream sends "Disconnect Monitor" for a Remote Monitor (`stream/ft-stream.cpp:1178-1181`). Vibepollo releases the client and erases its coordinator record (`remote_display_topology.cpp:698-706`), so its virtual output goes away and the remaining layout is recomposed.
4. On the new launch, Vibepollo reads the real monitors' current KDE positions as the baseline, then composes. With no saved placement the virtual monitor is appended to the right of the rightmost output, at y = 0 (`:922-928`). It is written to KWin with `kscreen-doctor` together with every other output (`private_display.cpp:2216`).
5. So any arrangement the user made by hand in KDE's display settings is overwritten for every Vibepollo-managed output on every activation. Other activations and releases recompose too, for example when a second Remote Monitor starts or stops.

Why side by side "works": the VR arrangement and Vibepollo's default happen to agree. A panel to the right of the real monitors in VR is put to the right of them in KDE, edge to edge.

Why the one above floats in the right-hand dead space:

- It is put at x = rightmost, y = 0 like the others. Being above anything is something Vibepollo can only do with a saved `"edge": "above"` placement, which Frametop never sends.
- Its y = 0 is the top of the baseline's coordinate space. In the PC layout recorded in the steam-frame notes (2026-11, the WayVR era), the real monitors sit at y = 1728 (DP-2 at 1152,1728 and HDMI-A-1 at 3072,1728). A virtual monitor at y = 0 that is less than 1728 logical px tall then touches nothing: up and to the right, in dead space. **(inferred: the current PC layout wasn't read.)**
- A virtual node has no `layout_width`, so the composition sizes it at its mode width in pixels (`remote_display_topology.cpp:874-880`). Real monitors are sized in logical px (`nvhttp.cpp:702-709`). When a virtual output's scale is above 1, the next output appended after it starts `width × (1 − 1/scale)` px further right than its logical edge, which leaves a gap. `place_relative` uses the same pixel sizes for above and below. **(code verified; effect on screen inferred)**
- If a saved placement anchors the screen to another client and that client isn't active yet, it falls back to "append right" for that activation (`:952-956`). After the headset goes on, panels start one by one, so the order matters. **(inferred: whether the user's Vibepollo has saved placements is unknown; it would be in Vibepollo's state file under `remote_display_layout`.)**

Why that breaks window moves with the keyboard (KWin `workspace.cpp:1306-1376`, `useractions.cpp:970-985`):

- Meta+Shift+Right and Meta+Shift+Left are KWin's defaults for **Window to Next/Previous Screen**. They step through all outputs in reading order. Two outputs are in the same row when neither's top is below the other's vertical centre; otherwise the one with the smaller top comes first. The list wraps around. A screen floating at y = 0 above a row that starts lower becomes the first screen in that order. From the rightmost real monitor, "next" wraps to it, and from it, "next" goes to the leftmost.
- "Window One Screen Up/Down/Left/Right" have no default key (`0`). If the user bound Meta+Shift+arrows to them, KWin keeps only the outputs whose ranges overlap the current one on the other axis (strict `<`/`>`, so edges that only touch don't count), sorts them by centre, and steps with wrap-around. A screen at the far right never overlaps the middle real monitor horizontally, so Up from the middle finds only itself and nothing moves. Right from the rightmost real monitor skips the floating screen unless they overlap vertically, and wraps to the leftmost.
- So the moves only work when the KDE geometry puts the top screen above the middle one, overlapping it horizontally, and puts the side-by-side ones overlapping vertically. Vibepollo's default never produces that for "above".

## 4. The Frame desktop: what it does with "above"

`arrangement()` already handles "above": a screen whose centre is within half a screen width sideways of another goes into the same column. For three in a row with one above the middle, the columns are `[L]`, `[Top, Mid]`, `[R]`. Each column is centred vertically in the tallest, so with equal heights H, L and R end up at y = H/2 while Mid is at y = H and Top at y = 0 (`ft_layout.py:2341-2352`). L and R then overlap both Top and Mid vertically. In KWin's Right/Left ordering, Top and Mid have the same horizontal centre and Top sorts first, so "Window One Screen to the Right" from L goes to Top rather than Mid. **(inferred from the code and KWin's sort; not tested.)** Nothing in this path runs when the headset is put on: it runs on moves, desktop start, `use`, `reset` and pin changes. It is not the source of the headset-on symptom.

## 5. WayVR (reference)

- Outputs: KWin creates `Virtual-<name>` for each `zkde_screencast_unstable_v1.stream_virtual_output_with_description` request (v4) and removes it when the stream closes (`wlx-capture/src/kde_virtual.rs:1-9`, `:323-353`). The name is stable because "KWin stores position and scale per connector name" (`:100-106`). KWin's own store remembers a position the user set across restarts.
- Placement (fork issue #15): when a single screen overlay is dropped, `OverlayTask::SyncKdeLayout` is queued (`wayvr/src/backend/input.rs:1064-1069`). It is queued again after a scale change settles (`kde_virtual.rs:1170-1186`). `sync_kde_layout` (`kde_virtual.rs:1456-1575`) measures every visible screen from a level, yaw-only head frame and calls `vr_layout::plan` (`wayvr/src/overlays/screen/vr_layout.rs:52-190`):
  - Real monitors are fixed. Each visible virtual screen is placed next to the screen it's closest to in VR, nearest first, so chains build outwards.
  - The side is chosen by the larger offset relative to the neighbour's size, measured in the neighbour's plane (metres to px), so it doesn't depend on where the head is. For "above" it sets `y = near.y − height` and clamps `x` so the two overlap horizontally by at least 1 px. The rectangle is pushed outwards past any overlap.
  - Everything is shifted so the top-left is 0,0, which may move the real monitors as a block, and written with `kscreen-doctor output.NAME.position.X,Y`, one run at a time (`kde_virtual.rs:1663-1780`).
  - The setting is `virtual_screens_follow_vr`, on by default (`wlx-common/src/config.rs:532-535`).
- Sizes are KWin's logical sizes from `wl_output` (`kde_virtual.rs:1505-1513`), so no pixel/logical mismatch.
- Does side by side work for the same reason? Partly. With #15, side by side and above both work because the VR arrangement drives the KDE one. In stock WayVR, or with #15 off, side by side works for Vibepollo's reason: KWin places an unknown new output at the right-most position (`outputconfigurationstore.cpp:753`, `:795`).

## 6. What the three share and where they differ

| | Frametop (Frame desktop) | Vibepollo (PC) | WayVR (PC) |
|---|---|---|---|
| Writes with | `kscreen-doctor` | `kscreen-doctor` (activation, HDR and retirement passes) | `kscreen-doctor` |
| Input | head-relative yaw/pitch of each screen | real monitors' KDE positions plus saved per-client edge placements; creation order | VR poses of every visible screen, KDE logical rects |
| Model | columns, each centred vertically | append right, or `place_relative` to one anchor | nearest neighbour, edge to edge, real monitors fixed |
| Above/below | yes (stacked in a column) | only with a saved `above`/`below` placement | yes |
| Normalised to 0,0 | starts at 0,0 | yes (`min_x`/`min_y`) | yes |
| Runs when | a desktop screen settles after a move, desktop start, profile use, reset | every Remote Monitor activation, release and recompose, which includes headset on and off | a screen is dropped; replan after scale settles |
| Sizes | logical (layout scale) | real monitors logical, virtual monitors pixels | logical |

## 7. Where a projection rule would have to hook in

**Both repos.** Frametop owns the VR positions and the headset-on event. Vibepollo owns the PC's KDE positions and rewrites them on every activation.

Frametop (`frametop`):

1. **The positions.** `pos`/`face`/`metres` of each remote display in `frametop-layout.json`, by host (`ft_layout.py:56-66`). The Frame-side `arrangement()` (`ft_layout.py:2221`) or WayVR's `plan()` are the existing models to reuse. The rule also needs each real monitor's VR panel (`display:ID` panels) as the fixed anchors, plus the PC's logical sizes (`GET /api/frametop/monitors` already returns modes and scales).
2. **When a remote panel is moved.** Today remote panels are left out on purpose (`Desktop()` in `screens/vrpanel.h:275`, the `!s.remote` check in `screens/vr.cpp:4511`). A per-host "PC layout follows" call would hang off the same move-end points that call `ArrangeDesktopSoon()` (`vr.cpp:2159`, `:2186`, `:2199`, `:2213`, `:6774`, `vrcarry.cpp:108/344/377`, `vrlayoutgrab.cpp:41`), or off a new `RunLayout` command, with `ft_layout` sending the result to the host.
3. **When the headset goes on.** `ft_remoteaway.back()` (`layout/ft_remoteaway.py:49-71`) has to send the placement **before** `start_remote` launches the Remote Monitors, the same way it sends `sync_monitors` first today.
4. **Connect and start.** `remote connect`/`set`, `start_remotes` (profiles, desktop start) and `place_remotes`, the places that already call `ft_hostmonitors.sync` (`docs/remote-displays.md`, "A PC's monitors").
5. **Transport and token.** Either `PUT /api/clients/display-layout` or a new Frametop route next to `/api/frametop/monitors`. The token Frametop makes today deliberately leaves out `/api/clients/display-layout` (`docs/remote-displays.md:514`), and the doc says not to call it (`:415`) because its baseline refresh is broken (next section).

Vibepollo (`frametop-vibepollo`):

6. **The composition.** `compose_locked`/`append_right`/`place_relative` (`src/remote_display_topology.cpp:33-61`, `:893-966`). The edge model can express "above the middle monitor, centred" but not a free offset or a 2-D grid. A Frametop rule would either send edge placements per client, anchored to real monitors or to other clients, or replace the composition with absolute positions from Frametop.
7. **Virtual sizes in logical px.** `layout_width`/`layout_height` for client nodes (`:874-880`). Without that fix, scaled virtual monitors leave gaps whatever rule is used.
8. **The layout endpoint's Linux baseline.** `refresh_remote_display_physical_baseline` (`src/confighttp.cpp:2853+`) fills origin and mode only under `_WIN32`, so on Linux the real monitors go in at 0,0 with the default mode. It writes the baseline only while no client is active (`refresh_idle_physical_baseline`, `remote_display_topology.cpp:173-180`), and an activation reads real positions again (`nvhttp.cpp:861`). It still needs fixing before Frametop uses that endpoint.
9. **The writer.** `remote_apply_composed_topology` (`private_display.cpp:2143-2216`) writes positions for real monitors too. That is where "real monitors fixed, only virtual ones move" gets enforced, or doesn't.
10. **The monitors plan.** With "Let Frametop control ... displays" on, `others_off` can turn real monitors off, which takes them out of the baseline an above/below placement anchors to. `put_back` restores their saved `place` (`frametop_monitors_kscreen.cpp:150-153`). The two writers have to agree.

KWin itself stays as it is. Its hotplug placement (`generateConfig`) only matters for the moment before Vibepollo's write. Its direction rules (section 3) set the requirement: a screen "above" must overlap its neighbour horizontally, and screens in a row must overlap vertically.

## 8. Not verified, and how to check (read-only, with the user's OK)

- The PC's current KDE layout and the Vibepollo log line "Linux Remote Monitor: applied a N-output composed desktop" around a headset-on. Read from the PC with `kscreen-doctor -j` and `/var/lib/vibepollo/logs` (root). Not read here.
- Whether the user's Vibepollo has saved placements (`remote_display_layout` in its state file). Don't use `GET /api/clients/display-layout` for this (item 8 above).
- Which shortcuts are actually bound to Meta+Shift+arrows on the PC (`~/.config/kglobalshortcutsrc`, `[kwin]`). KWin's default is Next/Previous screen on Left/Right only.
- Whether a WayVR with `virtual_screens_follow_vr` on runs on the PC at the same time. Two writers would fight over the layout. **(inferred risk)**

## Sources

- Frametop: `layout/ft_layout.py`, `layout/ft_hostmonitors.py`, `layout/ft_remoteaway.py`, `screens/vr.cpp`, `screens/vrpanel.h`, `screens/vrrecentre.cpp`, `screens/vrcarry.cpp`, `screens/vrlayoutgrab.cpp`, `stream/ft-stream.cpp`, `stream/host.h`, `docs/remote-displays.md` ("Host side", "A PC's monitors", "S3 results so far"), `docs/charts/G2-desktop.mmd`, `docs/charts/G6-remote.mmd`.
- Vibepollo: `src/remote_display_topology.{h,cpp}`, `src/nvhttp.cpp`, `src/confighttp.cpp`, `src/platform/linux/private_display.cpp`, `src/platform/linux/frametop_monitors_kscreen.cpp`, `src/virtual_display_scale.h`, `src_assets/common/assets/web/components/devices/DisplayTopologyEditor.vue`, commit f36bd188.
- WayVR: `wlx-capture/src/kde_virtual.rs`, `wayvr/src/overlays/screen/kde_virtual.rs`, `wayvr/src/overlays/screen/vr_layout.rs`, `wayvr/src/backend/input.rs`, `wayvr/src/windowing/manager.rs`, `wlx-common/src/config.rs`.
- KWin `master` 693756ec: `src/workspace.cpp` (`Workspace::findOutput`), `src/useractions.cpp` (shortcuts, `slotWindowTo*Screen`), `src/outputconfigurationstore.cpp` (`queryConfig`, `generateConfig`).
- Notes: `~/.agents/docs/projects/steam-frame.md` (frametop-pointer-kwin-fix, the 2026-11 PC layout), `~/.agents/docs/projects/wayvr.md`.
