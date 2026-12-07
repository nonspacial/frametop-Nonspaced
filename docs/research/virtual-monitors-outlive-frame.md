# Why virtual monitors outlive the Frame on the PC

Research for issue #11 (map #1, rule in #5 Q1 and Q8). Read-only. Code refs are `file:line` at these commits:

- frametop-vibepollo `nonspaced` 34ff0fd0 (tag `frametop-2.0.6` plus the KWin KMS layout fix)
- Frametop `origin/nonspaced` 7cef8c72

Read live on the PC on 2026-12-07 with the Frame off: `kscreen-doctor -o`/`-j`, `/sys/class/drm/*Virtual*`, `systemctl status vibepollo`, `journalctl -u vibepollo`, `pacman -Qi vibepollo`. Not read: `/var/lib/vibepollo/vibepollo.conf`, `/var/lib/vibepollo/vibepollo.log` and `/var/lib/vibepollo/logs` (root only; no sudo used) and the installed binary `/usr/libexec/vibeshine/vibepollo-host` (mode 0750 root:vibepollo). Anything marked **(inferred)** comes from reading code, not from a log or a test.

## Short answer

- **Releasing a Remote Monitor takes an explicit message unless a setting says otherwise.** Vibepollo releases one on "Disconnect Monitor" (which ft-stream sends on every clean exit), on unpair, and on the Web UI's client disconnect. When a stream just ends, Vibepollo releases it only if `remote_monitor_disconnect_on_stream_end` or `remote_monitor_disconnect_on_client_disconnect` is on. Both default to off.
- **A Frame that vanishes leaves the monitor retained with no expiry.** Vibepollo notices within the 10 s ping timeout and tears the session down. With both settings off it then marks the Remote Monitor "retryable" and keeps it for Resume. Nothing in the coordinator ever times a retained monitor out. Only a new launch from the same client, "Disconnect Monitor", unpair or a non-supervised Vibepollo exit removes it. A Vibepollo restart on this PC keeps it too, because the machine host asks for its displays to be preserved across the handoff.
- **Why it happened on 2026-12-07 (inferred).** Two things must both have been true: the Frame's "Disconnect Monitor" never arrived (it went off with the streams still running, or the network went before ft-stream's exit path ran), and "Remove Remote Monitor when its client disconnects" is off on this PC. Frametop's Linux host guide asks the user to turn that setting on (`host/linux/README.md:46`, `host/linux/get.sh:108-109`). The config file and the log would confirm both; they need root.
- **Where "stream gone, restore the desk layout" goes.** In Vibepollo, on the transport-lost branch of session teardown (`src/stream.cpp:4189-4204`), backed by a grace timer in the Remote Display coordinator (`src/remote_display_topology.cpp:644-650`). Vibepollo already does exactly this for the real monitors: the Frametop monitor plan holds while a display stream lives and puts the monitors back 15 s after the last one ends (`src/frametop_monitors.h:47-52`, `src/frametop_monitors.cpp:143-157`). Remote Monitor streams don't take that hold, so only half of the desk layout comes back by itself today.
- **The 1581 px gap is the composition using pixel width for virtual monitors.** `compose_locked` steps `rightmost` by `layout_width(node)`, and a Remote Monitor node has no `layout_width`, so it falls back to the mode width, 3840 (`src/remote_display_topology.cpp:874-876`, `:922-924`). The 1.7 scale is only applied later, by the writer (`src/platform/linux/private_display.cpp:2185-2196`). Real monitors are sized in logical px, which is why `Virtual-1` touches `HDMI-A-1` and `Virtual-2` doesn't touch `Virtual-1`.

## 1. What the PC shows now

`kscreen-doctor -o` and `-j`, 2026-12-07, Frame off:

| Output | Position | Pixels | Scale | Logical size | Right edge (logical) |
|---|---|---|---|---|---|
| DP-2 | 0,226 | 1920×1080 | 1 | 1920×1080 | 1920 |
| HDMI-A-1 | 1920,0 | 3840×2160 | 1.25 | 3072×1728 | 4992 |
| Virtual-1 | 4992,0 | 3840×2160 | 1.7 | 2259×1271 | 7251 |
| Virtual-2 | 8832,0 | 3840×2160 | 1.7 | 2259×1271 | 11091 |

- `Virtual-1` and `Virtual-2` are Vibepollo's own connectors: `/sys/class/drm/card1-Virtual-{1,2}` resolve to `/sys/devices/faux/vibeshine/drm/card1/`, both `connected` and `enabled`. `Virtual-3` to `Virtual-8` are `disconnected`. These are the vibeshine pool `discover_managed_outputs()` looks for (`private_display.cpp:330-357`), not WayVR outputs.
- `vibepollo.service` has been up since 2026-12-05 22:31, "generation 2". Package `vibepollo 2.0.6-1` (built 2026-11-24), with `vibepollo-host` replaced on 2026-12-03 by the KWin layout build, as the steam-frame notes say. The lifecycle files below last changed before the `frametop-2.0.6` tag (`remote_display_topology.cpp` and `remote_session.cpp` 2026-10-27, `stream.cpp` and `nvhttp.cpp` 2026-11-22), so the running host should have this code. **(inferred: the binary isn't readable)**
- `journalctl -u vibepollo` is readable but holds only warnings (a TLS warning every minute, one "Couldn't read the KWin output layout" at 05:05:37 on 12-07). Vibepollo's info log goes to `/var/lib/vibepollo/vibepollo.log` (the host's command line says `log_path=`), which needs root.

## 2. What releases a Remote Monitor today

A release is `coordinator_t::release_locked` (`src/remote_display_topology.cpp:756-870`). On Linux it composes the remaining layout (the physical baseline plus any other owners), writes it with `kscreen-doctor`, then disconnects the vibeshine connector (`remote_remove_owned_display`, `private_display.cpp:2386`). If any step fails it rolls back and leaves the monitor owned with `monitor_release_pending` set.

Paths that reach it:

| Trigger | Code | Condition |
|---|---|---|
| "Disconnect Monitor" (app id 2147483502) from the client | `src/nvhttp.cpp:4970-5014` → `remote_session::release_monitor` (`src/remote_session.cpp:551-559`) → `explicit_release` (`remote_display_topology.cpp:632-642`) | Always. Then `cleanup_virtual_display_if_idle()` |
| Session teardown | `src/stream.cpp:4189-4199`, decided by `disconnect_monitor_after_stream` (`src/remote_session.cpp:457-463`) | Only if `remote_monitor_disconnect_on_stream_end` is on, or `remote_monitor_disconnect_on_client_disconnect` is on and the session saw the client go (`client_disconnected`) |
| Web UI "disconnect client" (`confighttp.cpp:3089`) | `nvhttp::disconnect_client` (`src/nvhttp.cpp:7853-7895`) | Only with `remote_monitor_disconnect_on_client_disconnect` on |
| Unpair or revoked pairing | `revoke_paired_client_access` → `notify_monitor_unpair` → `unpair_client` (`src/nvhttp.cpp:7777-7792`, `remote_display_topology.cpp:698-713`) | Always |
| Vibepollo exits | `coordinator_t::shutdown` → `finalize_shutdown_locked` (`remote_display_topology.cpp:349-409`, `:720-744`) | Not on this PC: a supervised machine host calls `request_process_shutdown_preserve()` on SIGTERM and at shutdown (`src/main.cpp:495-497`, `:1096-1099`, `src/nvhttp.cpp:7731-7737`), and then `shutdown(true)` just forgets its clients while the writer and `disconnect_managed_output` do nothing (`remote_display_topology.cpp:722-731`, `private_display.cpp:386-409`, `:2027-2029`). **(inferred: not tested; what the next generation does with the preserved connectors wasn't traced)** |

Defaults: both settings are `false` (`src/config.cpp:939-940`, parsed at `:1968-1969`; `docs/configuration.md:1633-1642`). The Web UI calls them "Remove Remote Monitor when its stream ends" and "Remove Remote Monitor when its client disconnects" (`src_assets/common/assets/web/public/assets/locale/en.json:585-588`). The second one's description says "explicitly disconnects", but the code also counts a lost client (next section).

### Frametop's side

- ft-stream sends "Disconnect Monitor" at the end of every stream it opened as a Remote Monitor, whatever ended it: ft-screens closing its end, "quit", SIGTERM/SIGINT (`Stop`), or the connection being lost (`stream/ft-stream.cpp:64-65`, `:953-955`, `:1162-1181`). `PR_SET_PDEATHSIG` turns ft-screens dying into SIGTERM, so that path runs too.
- It is an HTTP call over the same network, made after `LiStopConnection()`. ft-screens SIGKILLs an ft-stream that hasn't ended 20 s after it was asked to (`screens/remote.c:84-88`, `:478-483`), and ft-stream's own watchdog ends it after 25 s (`kExitWatchdogS`, `ft-stream.cpp:132`, `:1167`). A kill, a hard power-off, a flat battery or Wi-Fi going down before the call means nothing reaches the PC. **(inferred: which of these happened on 12-07 is unknown)**
- Headset off: `ft_remoteaway.away()` stops every connected display's stream after 10 s off (`layout/ft_remoteaway.py:33-46`), so each ft-stream exits and releases its Remote Monitor while the Frame is still on the network. That covers #5's "headset comes off" with the Frame alive.
- `docs/remote-displays.md:143` says ft-stream reconnects with "Resume" (2147483501). ft-stream doesn't use that id. A relaunch of the Remote Monitor app by the same client is treated as an idempotent resume (`src/remote_session.cpp:296-301`), and in practice the exit path has already released the monitor. **(doc drift, worth a fix when that doc is next touched)**

## 3. Why nothing releases it when the Frame just disappears

1. The Frame stops answering. The control stream either gets an ENet DISCONNECT (`src/stream.cpp:1247-1253`) or, more likely for a powered-off Frame, misses pings until `pingTimeout`, 10 s by default (`src/config.cpp:999`, `src/stream.cpp:2188-2207`). Both set `client_disconnected = true` and stop the session.
2. Session teardown runs (`src/stream.cpp:4140-4204`). For a Remote Monitor it asks `disconnect_monitor_after_stream(false, false, true)`, which is `false` with the defaults.
3. So it takes the other branch: `notify_monitor_transport_lost` → `coordinator_t::transport_lost`, which sets `lifecycle = retryable` and the warning "Transport was lost; Remote Monitor ownership and desired settings were retained for Resume." (`remote_display_topology.cpp:644-650`). `remote_monitor` stays `true`. Nothing is recomposed or disconnected.
4. `reconcile_remote_monitor_owners()` (`src/nvhttp.cpp:278-290`) forgets an owner only when the coordinator no longer accepts it, and a retained monitor is still accepted, so the owner record stays.
5. `cleanup_virtual_display_if_idle_locked()` (`src/nvhttp.cpp:2225-2248`) defers while `has_live_managed_client_identity()` is true, and a retained `remote_monitor` makes it true (`remote_display_topology.cpp:205-212`). It logs "Deferring Linux private-display cleanup until the remaining managed client identities release ownership."
6. There is no timer anywhere on this path. `grep` of the coordinator for a deadline, idle or expiry finds none, and the only scheduled restore in Vibepollo's Frametop code is the monitor plan's (section 4).

So with both settings off, a lost Frame leaves its virtual monitors, and the layout composed around them, until the same client comes back. **(code verified; that this is what ran on 12-07 is inferred, see the log lines below)**

With "Remove Remote Monitor when its client disconnects" on, step 2 is `true` and the release runs about 10 s after the Frame goes. Frametop measured that on the Windows test PC: "A dropped connection removes the Remote Monitor at once (Vibepollo saw the disconnect within 3 s) ... With `remote_monitor_disconnect_on_client_disconnect = enabled`, a lost connection counts as a client disconnect." (`docs/remote-displays.md:432`). The Windows setup script turns it on (`host/windows/frametop-host-setup.ps1:67-68`). The Linux installer only tells the user to (`host/linux/get.sh:108-109`).

What the root-only files would confirm:

- `/var/lib/vibepollo/vibepollo.conf`: whether `remote_monitor_disconnect_on_client_disconnect` and `remote_monitor_disconnect_on_stream_end` are set (absent means off).
- `/var/lib/vibepollo/vibepollo.log` (or `logs/`) around the Frame going off: "Ping Timeout" or "CLIENT DISCONNECTED", then "Session ended" with no "Remote Monitor client disconnected" release, and later "Deferring Linux private-display cleanup until the remaining managed client identities release ownership." No "release monitor" call from the Frame. If the log instead shows a release that failed ("Linux Remote Monitor: ..." errors), the cause is a failed release kept for retry, not the setting.

## 4. Where a "stream gone, restore the desk layout" path goes

#5 says the PC must restore the desk layout on its own when the stream drops, and remove the virtual monitors. The Frame can't do this one: by definition it isn't there to send anything. The hook points, from cheapest to most complete:

**a. The setting (no code).** Turning on "Remove Remote Monitor when its client disconnects" makes Vibepollo release on ping timeout (10 s) and on ENet disconnect. Release recomposes the real monitors to the baseline and disconnects the connector. The cost is that a Wi-Fi drop longer than the ping timeout removes the virtual monitor and moves its windows. For Frametop that cost is already paid, since ft-stream releases on every exit it gets to run. This is a config change on the user's PC, so it's the user's call.

**b. A grace timer in Vibepollo (code).** Replace "retain forever" with "retain for a grace, then release":

- Trigger: the `else` branch at `src/stream.cpp:4200-4204`, which today only calls `notify_monitor_transport_lost`.
- Timer and release: in `coordinator_t::transport_lost` (`remote_display_topology.cpp:644-650`), record a deadline. When it passes and the generation is unchanged (no resume, since `activate_or_resume` bumps `state.generation`), run `release_locked` as `explicit_release` does, then `cleanup_after_owned_display_release()` (`src/nvhttp.cpp:8181-8185`) so the private-display cleanup that step 5 deferred runs.
- Precedent: `frametop_monitors::manager_t` already does this for real monitors, with an injected `schedule_fn`, a generation check and a retry while restoring fails (`src/frametop_monitors.h:40-52`, `:95-98`; `src/frametop_monitors.cpp:143-157`). Its 15 s grace is there "so a reconnect doesn't flash the monitors back on". The same reasoning fits a virtual monitor.
- Scope: Frametop-only (a setting such as a Frametop grace, or only for clients that hold a Frametop token), so stock Moonlight Resume keeps working as upstream intends. **(inferred design; not prototyped)**

**c. One owner for the whole desk layout (code, fits #5 best).** Today the two halves of the desk layout come back by different rules:

- Real monitors: the monitor plan's hold is taken only by `role_e::display` streams (`src/nvhttp.cpp:5195-5282`, `display_use_e::none` for "a virtual display"). It's dropped at session teardown (`src/stream.cpp:4279`), lost client included, and the monitors go back 15 s later.
- Virtual monitors: no hold, no grace, retained for Resume.

If Remote Monitor streams also held the plan, and the plan's restore also released Frametop's retained Remote Monitors, "stream gone" would put back both halves on one timer. The release also has to write the right positions. `release_locked` recomposes from `physical_baseline_`, which `refresh_remote_monitor_baseline` re-reads from KDE on every activation (`src/nvhttp.cpp:642-712`, called at `:861`). Once #5's VR layout moves real monitors, that baseline would be the VR layout, not the desk layout. The desk layout recorded when Frametop connects (#5 Q1) needs to be what the restore writes. **(inferred from the code; the VR-layout writer doesn't exist yet)**

Frametop's own part stays as it is: ft-stream's "Disconnect Monitor" on exit, `away()` on headset off, and the monitors plan's `put_back`. Frametop logging out and the Frame shutting down cleanly both go through ft-stream's exit path. Only the vanished-Frame case needs the PC.

## 5. The 3840 step

The composition, `coordinator_t::compose_locked` (`src/remote_display_topology.cpp:893-966`):

- `rightmost` starts at the largest `x + layout_width` of the physical baseline (`:895-896`). Real monitors' `layout_width` is logical: pixels divided by the KDE scale (`linux_remote_logical_dimension`, `src/nvhttp.cpp:601-611`, set at `:702-709`). HDMI-A-1: 1920 + 3840/1.25 = 4992.
- Each Remote Monitor with no saved placement goes through `append_right`: `node.x = rightmost; rightmost += layout_width(node);` (`:922-928`).
- A client node is built with only `configured_mode`/`last_requested_mode` (`:913-919`), no `layout_width`. So `layout_width(node)` returns `effective_mode(node).width` (`:874-876`), the stream's pixel width, 3840.
- The scale is chosen afterwards, per output, in the Linux writer: `virtual_display_scale::effective_factor(...)` then `output.NAME.scale.X` (`src/platform/linux/private_display.cpp:2185-2196`). With `virtual_display_scale_percent = 0`, the default (`src/config.cpp:968`), that's the output's current or retained scale, here 1.7. The position written is the composed one, shifted so the top-left is 0,0 (`:2215`).

Result: `Virtual-1` at 4992, touching HDMI-A-1. `Virtual-2` at 4992 + 3840 = 8832, while `Virtual-1` ends at 4992 + 2259 = 7251, a 1581 gap. `place_relative` uses the same `layout_width`/`layout_height` (`:33-61`), so a saved left, right, above or below placement is off by the same factor. `refresh_idle_physical_baseline` and the Web UI's layout snapshot (`:971-982`) report the same pixel sizes.

Fix: give a client node `layout_width = lround(width / scale)` and the same for height. The writer's scale has to be known when composing, either by moving the `effective_factor` decision into `resolve_mode`/the node (the `resolve_mode` callback already runs per client, `remote_display_topology.cpp:888-891`), or by composing with the retained scale. That's #5's "virtual monitors must be sized in logical units".

## 6. Not verified, and how to check (read-only, with the user's OK)

- The two `remote_monitor_disconnect_*` values in `/var/lib/vibepollo/vibepollo.conf` (root).
- The 12-07 log around the Frame going off (`/var/lib/vibepollo/vibepollo.log`, root): ping timeout, no release, deferred cleanup.
- How the Frame went off: a Frametop desktop log on the Frame would show whether ft-stream printed `release monitor: ...` (`ft-stream.cpp:1180`). The Frame is off, so not read.
- Whether a Vibepollo restart on this PC leaves the connectors and re-adopts them in the next generation (the code says it preserves them). Don't test without asking: it moves the user's screens.
- That the running `vibepollo-host` has this lifecycle code (binary not readable; inferred from the build history).

## Sources

- frametop-vibepollo: `src/remote_display_topology.cpp`, `src/remote_session.{h,cpp}`, `src/stream.cpp`, `src/rtsp.cpp`, `src/nvhttp.cpp`, `src/confighttp.cpp`, `src/config.{h,cpp}`, `src/main.cpp`, `src/frametop_monitors.{h,cpp}`, `src/virtual_display_scale.h`, `src/platform/linux/private_display.cpp`, `docs/configuration.md`, `src_assets/common/assets/web/public/assets/locale/en.json`.
- Frametop: `stream/ft-stream.cpp`, `stream/host.h`, `screens/remote.c`, `layout/ft_remoteaway.py`, `docs/remote-displays.md`, `host/linux/README.md`, `host/linux/get.sh`, `host/windows/frametop-host-setup.ps1`.
- Earlier research: `docs/research/kde-layout-placement.md` on `research/kde-layout-placement` (#2).
- Live PC: `kscreen-doctor -o`/`-j`, `/sys/class/drm/card1-Virtual-*`, `systemctl status vibepollo`, `journalctl -u vibepollo`, `pacman -Qi vibepollo`.
