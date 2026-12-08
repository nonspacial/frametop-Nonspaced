// Remote screens: displays of other machines as panels of their own (docs/remote-displays.md).
// Each is streamed by its own ft-stream process (stream/ft-stream.cpp, GPLv3, a separate
// program so this one stays MIT) or ft-appless process (stream/ft-appless.cpp, MIT, for
// apple:* macOS High Performance Screen Sharing displays), started here with one end of a
// SOCK_SEQPACKET socket pair as its fd 3 (child.h). ft-stream decodes into a ring of three RGBA buffers and hands their dmabufs
// over once; then "frame I" says buffer I holds a new picture. It goes to the panel through
// ft_vr_screen_present, like a KWin buffer, and the buffer shown before it goes back
// ("release"). The panel's pointer input, the keys typed while it has the keyboard, and how
// much of it you see ("attention") go the other way; the protocol is in ft-stream.cpp. A
// room's panel also hears "leave" when the pointer has left it (pointer_on, below). Key and
// pointer input waits for a stream to take it (ft-stream's "input": ready, below), and a key's or
// a button's press or release its socket has no room for waits there, in order (say_ordered), each
// press its host has down keeping a place for its release.
//
// Commands (on @ft_screens, from ft-layout):
//   remote <N> start <client> <host> <app> <W>x<H> <fps> <kbit/s> <metres> [key=APP] [label]
//       runs remote screen N (FT_REMOTE_FIRST and up): ft-stream's client name (its paired
//       certificate), the host's address, what to stream (display:DEVICE, monitor, primary),
//       the stream's size and rate (kbit/s 0: ft-stream picks), the panel's width until the
//       layout says, and the panel's name. key=APP (a PC window's app): its tile memory's key
//       is that app's, not the window's, so its next window comes as this one was (tiled, or in
//       the room: vrtiles.cpp's TileKnown). Again with the same settings: nothing changes;
//       with others, the stream starts over.
//   remote <N> peer <panel> <W>x<H> <metres> [label]
//       (from ft-roompanels) remote screen N shows a panel someone shares in a Together room
//       (docs/together.md): its id there, its video's size, and the panel's width and name
//       here. Its program is ft-peerpanel (together/ft-peerpanel.cpp), which speaks ft-stream's
//       words and takes the video from ft-together; its client is "peer-<panel>", and it has
//       no host: nothing of a host's queue below holds for it.
//   remote <N> scale <S> [<W>x<H>] [answer]   a PC app window's scale as its PC has it now (0: its PC
//       takes none), for its bar's menu, and its size at it; its stream goes on. answer: to the scale
//       ft-screens asked ft-layout for.
//   remote <N> stop
//   remotes  -> "ok <count> <N>:<client>:<state>:<W>x<H> ..."   (state: queued, starting,
//               connecting, live, lost)
// A host's streams start one after another ("queued" until then), and none starts while a
// stream of the same display or host is still on its way out: see host_busy.
// A stream that ends starts again, after 2 s, then longer after quick failures (up to 30 s),
// unless it streamed a window that closed on the host: that panel goes. A window panel's
// first try again comes after 0.2 s.
// Its panel keeps the last picture meanwhile. ft-stream logs to
// $XDG_RUNTIME_DIR/frametop-remote-<N>.log.
#define _GNU_SOURCE
#include "remote.h"

#include "child.h"

#include <drm_fourcc.h>
#include <errno.h>
#include <linux/input-event-codes.h>
#include <fcntl.h>
#include <limits.h>
#include <signal.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

#define WLR_USE_UNSTABLE
#include <wlr/util/log.h>

// An ordered message is at most this long ("blur keep" with its codes), and at most this many wait. Each
// press its host has down from here keeps a place among them for its release (struct remote's down), so
// a press is taken only while its release would find room too (a half for presses and a
// half for releases let a release take the place of one held from before the socket filled).
#define FT_REMOTE_QUEUED 176
#ifndef FT_REMOTE_QUEUE
#define FT_REMOTE_QUEUE 64
#endif
// What a host has down from here, in struct remote's down: a key's code (a key, a touch's key and someone
// else's are one key there: ft-stream's Keys), a mouse button's with FT_REMOTE_BUTTON, typing's focus (the
// shared clipboard went there: "blur" brings it back; once, however many clicks say "focus" again) and
// gamepad mode's pad ("pad off"). Left Alt down there keeps two places more (FT_REMOTE_GUARD) for the F24
// guard before a lone Alt's release (touchmods.h's ft_touch_up), so that release goes whole: F24 down, F24
// up, Alt up. Without them, F24's press could find no room while Alt's release went in its own place, and
// the host opened its menu bar on the bare Alt.
#define FT_REMOTE_BUTTON 0x10000u
#define FT_REMOTE_FOCUS 0x20000u
#define FT_REMOTE_PAD 0x20001u
#define FT_REMOTE_GUARD 0x20002u

struct remote {
    bool used;
    int index;  // the screen's index (its number - 1)
    char client[64], host[64], app[192], label[96];
    char key[96];   // its tile memory's app ("app:APP": a PC window's, the same for each of the app's windows), or empty: app
    int width, height, fps, bitrate;
    double metres;
    pid_t pid;  // ft-stream, 0 when not running
    int fd;     // our end of its socket, -1 when not connected
    struct wl_event_source *source;
    struct ft_dmabuf ring[3];  // its buffers; each is also the key its SteamVR import is kept under
    bool have_ring;
    int shown;             // the ring buffer on the panel, -1 none
    char state[96];        // as ft-stream last said
    int attention;         // what it was last told, -1 nothing yet
    uint32_t restart_at;   // ms: start it then (0: not waiting to)
    uint32_t started_ms;
    int failures;          // quick ends in a row, for the back-off
    uint32_t quit_at;      // ms: it was asked to end then (0: it wasn't), for the SIGKILL
    // It takes input: ft-stream said "input" (Moonlight's connection is up, before its first picture), or a
    // program that doesn't say so said "state live". Until then no key or pointer input goes to it, and
    // when it does, nothing ft-screens held there is down on the host (ft_screens_remote_reset, once).
    bool ready;
    // Key transitions (and the rest that must keep their order: a button and its move, focus, blur) its
    // socket had no room for, oldest first: they go as it has room (writable), and with the connection.
    char queue[FT_REMOTE_QUEUE][FT_REMOTE_QUEUED];
    unsigned queue_at, queued;
    // What its host has down from here (FT_REMOTE_BUTTON above): each press its socket took, sent or waiting,
    // whose release it hasn't taken yet (one for each press). Each keeps a place in the queue for that release (queued + n_down
    // never passes FT_REMOTE_QUEUE); a release of anything else goes nowhere (its press didn't either).
    uint32_t down[FT_REMOTE_QUEUE];
    unsigned n_down;
    // Ring buffers taken off the panel whose "release" its socket had no room for: they go as it has room,
    // after what waits in order (dropped, a KWin window's stream ran out of its three and its
    // picture stopped). Forgotten with the ring and the connection.
    bool owed[3];
};

// How long an ft-stream asked to end gets before SIGKILL: its way out stops the connection, then
// releases a Remote Monitor over HTTP (15 s at most, stream/host.cpp).
#ifndef FT_REMOTE_QUIT_MS
#define FT_REMOTE_QUIT_MS 20000
#endif

static struct remote g_remotes[FT_REMOTE_MAX];
static struct wl_event_loop *g_loop;
static bool g_vr;
// ft-stream, ft-appless and ft-peerpanel (found at start: a rebuild replaces our own file)
static char g_stream[PATH_MAX], g_appless[PATH_MAX], g_peerpanel[PATH_MAX];
// Which remote screen each mouse button (BTN_LEFT + n) went down on, -1 none. Vibepollo takes a
// button's release only from the client that pressed it (mouse_press_owner in its input.cpp),
// so a window carried onto another of the host's displays is dropped through the stream it was
// picked up on: the release there went to the display under the laser, and the window stayed
// on the pointer (2026-10-07). The pointer's moves still go to the display it's on.
static int g_pressed_on[8] = {-1, -1, -1, -1, -1, -1, -1, -1};

static uint32_t now_ms(void) {
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (uint32_t)(t.tv_sec * 1000 + t.tv_nsec / 1000000);
}

static struct remote *find(int index) {
    for (int i = 0; i < FT_REMOTE_MAX; ++i)
        if (g_remotes[i].used && g_remotes[i].index == index) return &g_remotes[i];
    return NULL;
}

// A message that may go missing (a pointer move, a scroll, a ring buffer back, attention): it goes now or
// not at all, and not past ordered ones still waiting. False if it didn't go.
static bool say(struct remote *r, const char *fmt, ...) __attribute__((format(printf, 2, 3)));
static bool say(struct remote *r, const char *fmt, ...) {
    if (r->fd < 0 || r->queued) return false;
    char msg[600];
    va_list a;
    va_start(a, fmt);
    const int n = vsnprintf(msg, sizeof msg, fmt, a);
    va_end(a);
    return n > 0 && n < (int)sizeof msg && send(r->fd, msg, (size_t)n, MSG_NOSIGNAL | MSG_DONTWAIT) == n;
}

// Its socket is watched for room while something waits for it.
static void watch(struct remote *r) {
    const bool owed = r->owed[0] || r->owed[1] || r->owed[2];
    if (r->source) wl_event_source_fd_update(r->source, WL_EVENT_READABLE | (r->queued || owed ? WL_EVENT_WRITABLE : 0));
}

// Ring buffer i is off the panel: it goes back to the stream, now or as its socket has room.
static void give_back(struct remote *r, int i) {
    r->owed[i] = !say(r, "release %d", i);
    if (r->owed[i]) watch(r);
}

// The ordered messages that waited go, oldest first, while the socket has room, then the ring buffers owed
// back; with none left it's no longer watched for room (issue #36: a key-up the socket had no room for was
// lost, and the key stayed down on the host).
static void flush(struct remote *r) {
    while (r->queued && r->fd >= 0) {
        const char *m = r->queue[r->queue_at];
        if (send(r->fd, m, strlen(m), MSG_NOSIGNAL | MSG_DONTWAIT) < 0 && (errno == EAGAIN || errno == EWOULDBLOCK)) break;
        r->queue_at = (r->queue_at + 1) % FT_REMOTE_QUEUE, --r->queued;   // (gone, or the stream is: it closes)
    }
    for (int i = 0; i < 3; ++i)
        if (r->owed[i] && say(r, "release %d", i)) r->owed[i] = false;
    watch(r);
}

// The places in the queue no press keeps for its release.
static unsigned room(const struct remote *r) { return FT_REMOTE_QUEUE - r->queued - r->n_down; }

// Where `id` is in what its host has down (-1: it isn't).
static int down_at(const struct remote *r, uint32_t id) {
    for (unsigned i = 0; i < r->n_down; ++i)
        if (r->down[i] == id) return (int)i;
    return -1;
}

static void forget_down(struct remote *r, unsigned i) { r->down[i] = r->down[--r->n_down]; }

// How many places the F24 guard keeps there (two while Left Alt is down: FT_REMOTE_GUARD above).
static unsigned guards(const struct remote *r) {
    unsigned n = 0;
    for (unsigned i = 0; i < r->n_down; ++i) n += r->down[i] == FT_REMOTE_GUARD;
    return n;
}

// With no Left Alt down there, the places its guard kept go.
static void unguard(struct remote *r) {
    if (down_at(r, KEY_LEFTALT) >= 0) return;
    for (int g; (g = down_at(r, FT_REMOTE_GUARD)) >= 0;) forget_down(r, (unsigned)g);
}

// msg goes now, or waits behind those before it; `keep`: the places it leaves free besides its own (a
// press's: one, for its release). False if there's no room for it.
static bool put(struct remote *r, const char *msg, int n, unsigned keep) {
    if (!r->queued && room(r) >= keep &&
        (send(r->fd, msg, (size_t)n, MSG_NOSIGNAL | MSG_DONTWAIT) == n || (errno != EAGAIN && errno != EWOULDBLOCK)))
        return true;   // (it went, or the stream is gone: its socket closes)
    if (room(r) < keep + 1) return false;
    memcpy(r->queue[(r->queue_at + r->queued++) % FT_REMOTE_QUEUE], msg, (size_t)n + 1);
    watch(r);
    return true;
}

// A message whose order matters, and what it is to what the host has down:
//   FT_SAY_PRESS    `id` goes down there: it's taken only while its release would find room too, so a
//                   press that went is never left without its release; one that finds none goes nowhere
//   FT_SAY_RELEASE  `id` comes up there: it goes (in its press's place) if its press went, and nowhere if not
//   FT_SAY_OTHER    a button's move: it goes if there's a place nobody keeps
// A press of what's down there already keeps a place of its own: each release goes (the wearer's and someone
// else's button on one host are one button there, and each lets go of it). Left Alt's press keeps the places
// of its F24 guard too (FT_REMOTE_GUARD), and its last release lets them go.
// It goes now, or waits behind those before it until the socket has room. A press that also brings the
// shared clipboard there (a typing key's: `focus`) keeps a place for the blur that brings it back too.
// True if it went or waits.
enum say_is { FT_SAY_PRESS, FT_SAY_RELEASE, FT_SAY_OTHER };
// The places a press of `id` keeps besides its own: its release's, the blur's if it brings typing's focus
// there (`focus`), and Left Alt's F24 guard's two.
static unsigned press_focus(const struct remote *r, bool focus) { return focus && down_at(r, FT_REMOTE_FOCUS) < 0; }
static unsigned press_guard(const struct remote *r, uint32_t id) { return id == KEY_LEFTALT ? 2 - guards(r) : 0; }
static unsigned press_keeps(const struct remote *r, uint32_t id, bool focus) { return 1 + press_focus(r, focus) + press_guard(r, id); }
// A press of `id` finds room now (put's test; one whose send then meets a full socket with every place
// kept is still turned away).
static bool press_fits(const struct remote *r, uint32_t id, bool focus) {
    const unsigned keep = press_keeps(r, id, focus);
    return r->fd >= 0 && (room(r) >= keep + 1 || (!r->queued && room(r) >= keep));
}
static bool ordered(struct remote *r, enum say_is is, uint32_t id, bool focus, const char *msg, int n) {
    if (r->fd < 0 || n <= 0 || n >= FT_REMOTE_QUEUED) return false;
    const int at = down_at(r, id);
    if (is == FT_SAY_RELEASE) {
        if (at < 0) {
            wlr_log(WLR_DEBUG, "remote %d: \"%s\" goes nowhere: its press didn't go", r->index + 1, msg);
            return false;
        }
        forget_down(r, (unsigned)at);
        if (id == KEY_LEFTALT) unguard(r);
    }
    const unsigned guard = is == FT_SAY_PRESS ? press_guard(r, id) : 0;
    focus = is == FT_SAY_PRESS && press_focus(r, focus);
    if (!put(r, msg, n, is == FT_SAY_PRESS ? press_keeps(r, id, focus) : 0)) {
        wlr_log(WLR_ERROR, "remote %d: its socket has had no room for %u messages, \"%s\" dropped", r->index + 1, r->queued, msg);
        return false;
    }
    if (is == FT_SAY_PRESS) r->down[r->n_down++] = id;
    if (focus) r->down[r->n_down++] = FT_REMOTE_FOCUS;
    for (unsigned g = 0; g < guard; ++g) r->down[r->n_down++] = FT_REMOTE_GUARD;
    return true;
}
static bool say_ordered(struct remote *r, enum say_is is, uint32_t id, const char *fmt, ...) __attribute__((format(printf, 4, 5)));
static bool say_ordered(struct remote *r, enum say_is is, uint32_t id, const char *fmt, ...) {
    char msg[FT_REMOTE_QUEUED];
    va_list a;
    va_start(a, fmt);
    const int n = vsnprintf(msg, sizeof msg, fmt, a);
    va_end(a);
    return ordered(r, is, id, false, msg, n);
}

// Drops the ring's imports and closes its buffers (a new ring came, or the screen went).
static void forget_ring(struct remote *r) {
    memset(r->owed, 0, sizeof r->owed);   // (none of these is the new ring's)
    if (!r->have_ring) return;
    for (int i = 0; i < 3; ++i) {
        ft_vr_forget(&r->ring[i]);
        close(r->ring[i].fd[0]);
    }
    r->have_ring = false;
    r->shown = -1;
}

static void disconnect(struct remote *r) {
    if (r->source) wl_event_source_remove(r->source);
    r->source = NULL;
    if (r->fd >= 0) close(r->fd), ft_screens_remote_reset(r->index);   // (nothing is down on its host from us now)
    r->fd = -1;
    r->ready = false;
    r->queue_at = r->queued = 0;   // (what waited goes nowhere: the host lets go of what came before)
    r->n_down = 0;
    memset(r->owed, 0, sizeof r->owed);
}

// It takes input from here on: nothing ft-screens held there reached its host (what was said before went
// nowhere), so what it holds there starts from nothing, and the touch presses its own again.
static void takes_input(struct remote *r, const char *why) {
    if (r->ready) return;
    r->ready = true;
    ft_screens_remote_reset(r->index);
    wlr_log(WLR_INFO, "remote %d: takes input (%s)", r->index + 1, why);
}

static void message(struct remote *r, const char *msg, const int *fds, int nfds) {
    unsigned w, h, format, offset, stride;
    unsigned long long modifier;
    int i;
    if (strncmp(msg, "state ", 6) == 0) {
        const bool was_live = strncmp(r->state, "live", 4) == 0;
        snprintf(r->state, sizeof r->state, "%.95s", msg + 6);
        wlr_log(WLR_INFO, "remote %d (%s): %s", r->index + 1, r->client, r->state);
        // Live: a program that doesn't say "input" takes it from here on. One that did (ft-stream: Moonlight
        // takes input before the first picture) keeps what ft-screens holds there since (a touch's
        // Shift pressed between the two was forgotten here, and its release never sent).
        if (strncmp(r->state, "live", 4) == 0) r->failures = 0, takes_input(r, "live");
        // a PC monitor's stream live (the PC awake): its PC's KDE layout again, which tells its centre panel (#19, #50). After its
        // input boundary above; a panel shown again while it waited opens its row on the first picture, later
        // (vrhideslide.cpp's slidewait, #23)
        if (!was_live && strncmp(r->state, "live", 4) == 0 && (!strncmp(r->app, "display:", 8) || !strcmp(r->app, "monitor")))
            ft_vr_remote_live(r->index);
        // On its way out by itself: its exit gets FT_REMOTE_QUIT_MS, as a stop's does. One that
        // hung there (the decoder's close, Disconnect Monitor) used to hold every display of its
        // host for good.
        if (strncmp(r->state, "lost", 4) == 0 && r->pid > 0 && !r->quit_at) r->quit_at = now_ms() | 1;
    } else if (strcmp(msg, "input") == 0) {
        takes_input(r, "its connection is up");
    } else if (sscanf(msg, "buffers %u %u %x %llx %u %u", &w, &h, &format, &modifier, &offset, &stride) == 6 &&
               nfds == 3 && w > 0 && h > 0 && w <= 16384 && h <= 16384) {
        forget_ring(r);
        for (int k = 0; k < 3; ++k) {
            r->ring[k] = (struct ft_dmabuf){.width = (int)w, .height = (int)h, .format = format,
                                            .modifier = modifier, .n_planes = 1};
            r->ring[k].offset[0] = offset, r->ring[k].stride[0] = stride, r->ring[k].fd[0] = fds[k];
        }
        r->have_ring = true;
        wlr_log(WLR_INFO, "remote %d: %ux%u buffers, modifier 0x%llx", r->index + 1, w, h, modifier);
        return;  // the fds are the ring's now
    } else if (sscanf(msg, "frame %d", &i) == 1 && r->have_ring && i >= 0 && i < 3) {
        r->owed[i] = false;   // (it's the stream's again)
        if (ft_vr_screen_present(r->index, &r->ring[i], &r->ring[i])) {
            if (r->shown >= 0 && r->shown != i) give_back(r, r->shown);
            r->shown = i;
        } else {
            give_back(r, i);
        }
    }
    for (int k = 0; k < nfds; ++k) close(fds[k]);
}

// A display the host says isn't there (404: a Remote Monitor or display that went) waits longer
// between tries than other failures: every 30 s for good filled the logs and took the host's one
// stream operation each time. Connect it again, and it tries at once.
#define FT_REMOTE_WAIT_MAX_MS 30000
#define FT_REMOTE_WAIT_404_MS 300000
// A window panel's stream that ends tries again at once: the host ends it when its window
// closed (Super+W on it), and the answer to that try (404) is what takes the panel away. It
// used to keep its last picture for the usual 2 s first.
#define FT_REMOTE_WINDOW_RETRY_MS 200

static void schedule_restart(struct remote *r) {
    const uint32_t ran = now_ms() - r->started_ms;
    r->failures = ran < 20000 ? r->failures + 1 : 0;
    const uint32_t most = strncmp(r->state, "lost 404", 8) == 0 ? FT_REMOTE_WAIT_404_MS : FT_REMOTE_WAIT_MAX_MS;
    uint32_t wait = 2000;
    for (int k = 1; k < r->failures && wait < most; ++k) wait *= 2;
    if (wait > most) wait = most;
    if (!strncmp(r->app, "window:", 7) && r->failures <= 1 && strncmp(r->state, "lost 404", 8) != 0)
        wait = FT_REMOTE_WINDOW_RETRY_MS;
    r->restart_at = now_ms() + wait;
    if (!r->restart_at) r->restart_at = 1;
    wlr_log(WLR_INFO, "remote %d: starting it again in %.1f s", r->index + 1, wait / 1000.0);
}

static int readable(int fd, uint32_t mask, void *data) {
    struct remote *r = data;
    if (mask & WL_EVENT_WRITABLE) flush(r);
    for (;;) {
        char buf[512];
        char control[CMSG_SPACE(sizeof(int) * 4)];
        struct iovec iov = {buf, sizeof buf - 1};
        struct msghdr m = {.msg_iov = &iov, .msg_iovlen = 1, .msg_control = control, .msg_controllen = sizeof control};
        const ssize_t n = recvmsg(fd, &m, MSG_DONTWAIT | MSG_CMSG_CLOEXEC);
        if (n < 0 && (errno == EAGAIN || errno == EINTR)) break;
        if (n <= 0) {  // ft-stream is gone: its exit (SIGCHLD) sets up the restart
            wlr_log(WLR_INFO, "remote %d: stream closed", r->index + 1);
            if (strncmp(r->state, "lost", 4) != 0) snprintf(r->state, sizeof r->state, "lost");  // keeps the why
            if (r->pid > 0 && !r->quit_at) r->quit_at = now_ms() | 1;  // as for "lost" (message)
            disconnect(r);
            return 0;
        }
        buf[n] = 0;
        int fds[4], nfds = 0;
        for (struct cmsghdr *c = CMSG_FIRSTHDR(&m); c; c = CMSG_NXTHDR(&m, c)) {
            if (c->cmsg_level != SOL_SOCKET || c->cmsg_type != SCM_RIGHTS) continue;
            const int got = (int)((c->cmsg_len - CMSG_LEN(0)) / sizeof(int));
            for (int k = 0; k < got; ++k) {
                int f;
                memcpy(&f, CMSG_DATA(c) + k * sizeof(int), sizeof f);
                if (nfds < 4) fds[nfds++] = f;
                else close(f);
            }
        }
        message(r, buf, fds, nfds);
    }
    return 0;
}

// A panel of a Together room (the "peer" command): ft-peerpanel brings its pictures.
static bool is_peer(const struct remote *r) { return !strncmp(r->app, "peer:", 5); }
static bool is_apple(const struct remote *r) { return !strncmp(r->app, "apple:", 6); }

static void log_path(const struct remote *r, char *out, size_t size) {
    const char *runtime = getenv("XDG_RUNTIME_DIR");
    snprintf(out, size, "%s/frametop-remote-%d.log", runtime && *runtime ? runtime : "/tmp", r->index + 1);
}

static bool start_stream(struct remote *r) {
    r->restart_at = 0;
    r->quit_at = 0;
    r->started_ms = now_ms();
    snprintf(r->state, sizeof r->state, "lost");
    char *exe = is_peer(r) ? g_peerpanel : is_apple(r) ? g_appless : g_stream, log[PATH_MAX];
    if (!*exe) return false;
    log_path(r, log, sizeof log);
    char size[32], fps[16], bitrate[16];
    snprintf(size, sizeof size, "%dx%d", r->width, r->height);
    snprintf(fps, sizeof fps, "%d", r->fps);
    snprintf(bitrate, sizeof bitrate, "%d", r->bitrate);
    char *stream[] = {exe,  "stream", r->host,  "--id", r->client, "--fd",      "3",     "--app", r->app,
                      "--size", size, "--fps", fps,     "--bitrate", bitrate, NULL};
    // The room's ft-together, when it isn't the usual one (tests).
    char *room = getenv("FT_TOGETHER_SOCKET");
    char *peer[] = {exe, "--panel", r->app + 5, "--fd", "3", room && *room ? "--socket" : NULL, room, NULL};
    r->fd = ft_child_spawn(is_peer(r) ? peer : stream, log, &r->pid);
    if (r->fd < 0) {
        wlr_log(WLR_ERROR, "remote %d: can't run %s: %s", r->index + 1, exe, strerror(errno));
        r->pid = 0;
        return false;
    }
    r->source = wl_event_loop_add_fd(g_loop, r->fd, WL_EVENT_READABLE, readable, r);
    r->attention = -1;
    snprintf(r->state, sizeof r->state, "starting");
    // What SteamVR imports: ft-stream allocates its ring with one of these.
    uint64_t mods[32];
    const int n = ft_vr_modifiers(DRM_FORMAT_ABGR8888, mods, 32);
    char msg[600];
    int at = snprintf(msg, sizeof msg, "modifiers");
    for (int k = 0; k < n && at < (int)sizeof msg - 20; ++k) at += snprintf(msg + at, sizeof msg - at, " %llx", (unsigned long long)mods[k]);
    send(r->fd, msg, (size_t)at, MSG_NOSIGNAL | MSG_DONTWAIT);
    wlr_log(WLR_INFO, "remote %d: started %s (pid %d) for %s on %s, %s at %d fps (log %s)", r->index + 1,
            is_peer(r) ? "ft-peerpanel" : is_apple(r) ? "ft-appless" : "ft-stream",
            r->pid, r->app, *r->host ? r->host : "the room", size, r->fps, log);
    return true;
}

// Asks a running ft-stream to end. `end`: its panel goes ("quit end": the headset off, disconnected, put
// away, removed), so its stream tells its host it ended on purpose ("Disconnect Monitor": a Remote Monitor
// released, and #15: the PC's desk layout comes back without the grace a lost stream waits); else it
// starts over ("quit": new settings, a route), says nothing of the kind, and the host keeps a Remote
// Monitor for the launch after (stream/hostrelease.h).
static void stop_stream(struct remote *r, bool end) {
    if (r->fd >= 0) send(r->fd, end ? "quit end" : "quit", end ? 8 : 4, MSG_NOSIGNAL | MSG_DONTWAIT);   // (past what waits: that goes nowhere now)
    disconnect(r);
    if (r->pid <= 0) return;
    kill(r->pid, SIGTERM);
    if (!r->quit_at) r->quit_at = now_ms() | 1;
}

// On its way out, not reaped yet: asked to end (its socket closed), or it said it lost the
// stream. Its exit may still be releasing a Remote Monitor.
static bool leaving(const struct remote *o) { return o->pid != 0 && (o->fd < 0 || !strncmp(o->state, "lost", 4)); }

// Vibepollo takes one stream operation at a time ("Another stream operation is still
// running"), and a Remote Monitor appearing while another display's capture starts leaves that
// one without a picture (2026-10-07: three started at once, two never got a frame). So a host's
// streams start one after another: the next once the last is live, lost, or 20 s old. And not
// while one of the host's, or an old one of this display's, is on its way out: a stop and a
// start (ft-layout's route change, Connected off and on) had the new stream connecting while
// the old one released its Remote Monitor, two ft-streams for one display.
// A room's panel has no host: it waits only for an old program of its own screen.
static bool host_busy(const struct remote *r) {
    for (int i = 0; i < FT_REMOTE_MAX; ++i) {
        const struct remote *o = &g_remotes[i];
        if (o == r || o->pid == 0) continue;
        const bool host = *r->host && !strcmp(o->host, r->host);
        if (leaving(o) && (o->index == r->index || host)) return true;
        if (!o->used || !host) continue;
        const bool starting = !strncmp(o->state, "starting", 8) || !strncmp(o->state, "connecting", 10);
        if (starting && now_ms() - o->started_ms < 20000) return true;
    }
    return false;
}

void ft_remote_init(struct wl_event_loop *loop, bool vr) {
    g_loop = loop;
    g_vr = vr;
    if (!ft_child_path("FT_STREAM", "stream", "ft-stream", g_stream, sizeof g_stream)) g_stream[0] = 0;
    if (!ft_child_path("FT_APPLESS", "stream", "ft-appless", g_appless, sizeof g_appless)) g_appless[0] = 0;
    if (!ft_child_path("FT_PEERPANEL", "together", "ft-peerpanel", g_peerpanel, sizeof g_peerpanel)) g_peerpanel[0] = 0;
    for (int i = 0; i < FT_REMOTE_MAX; ++i) g_remotes[i].fd = -1, g_remotes[i].shown = -1;
}

static void drop(struct remote *r, bool end);

// Every stream ends and none starts again: a remote stays unused, so a restart that was waiting
// (a display given new settings, its old stream not reaped yet) doesn't start one after this.
void ft_remote_shutdown(void) {
    for (int i = 0; i < FT_REMOTE_MAX; ++i) {
        struct remote *r = &g_remotes[i];
        if (r->used) {
            drop(r, true);  // the panel goes before its textures
        } else {
            stop_stream(r, false);
            forget_ring(r);
        }
    }
}

bool ft_remote_is(int index) { return find(index) != NULL; }

// The headset is off (vr.cpp, remoteaway.h): a display's stream doesn't start until it's back on.
static bool g_away;
void ft_remote_away(bool away) { g_away = away; }

const char *ft_remote_host(int index) {
    const struct remote *r = find(index);
    return r ? r->host : NULL;
}

const char *ft_remote_app(int index) {
    const struct remote *r = find(index);
    return r ? r->app : NULL;
}

// The remote screen the pointer is on (its index), -1 none. A room's panel hears when the
// pointer has left it ("leave"), because the others in the room see where it points
// (together/local/panelhand.h). SteamVR's own word for that doesn't always come (a 3D mouse or
// a gaze that moves on says none), so the pointer turning up anywhere else counts too.
static int g_pointer_on = -1;

static void pointer_on(int index) {
    if (g_pointer_on == index) return;
    struct remote *was = find(g_pointer_on);
    if (was && is_peer(was)) say(was, "leave");
    g_pointer_on = index;
}

void ft_remote_pointer_away(void) { pointer_on(-1); }

// Input for remote screen `index`: the one there, if it takes input yet (ready).
static struct remote *input_to(int index) {
    struct remote *r = find(index);
    return r && r->ready ? r : NULL;
}

int ft_remote_event(const struct ft_event *e) {
    struct remote *r = find(e->screen);
    if (!r) return -1;
    if (e->type == FT_LEAVE) {
        if (g_pointer_on == r->index) pointer_on(-1);
        return -1;
    }
    if (e->type == FT_MOTION || e->type == FT_BUTTON || e->type == FT_SCROLL) pointer_on(r->index);
    // A button's release goes through the stream its press went down on, whether or not the one under the
    // laser takes input yet (a press on a live panel released over one still connecting went
    // nowhere, and the button stayed down on the first host).
    struct remote *by = r;
    const int b = (int)e->button - BTN_LEFT;
    if (e->type == FT_BUTTON && b >= 0 && b < 8) {
        if (e->pressed) {
            if (r->ready) g_pressed_on[b] = r->index;
        } else if (g_pressed_on[b] >= 0) {
            by = find(g_pressed_on[b]);   // (NULL: that stream went, and its host let go of the button)
            g_pressed_on[b] = -1;
        }
    }
    const int w = r->have_ring ? r->ring[0].width : r->width, h = r->have_ring ? r->ring[0].height : r->height;
    const bool inside = e->x >= 0 && e->y >= 0 && e->x < w && e->y < h;
    if (e->type == FT_BUTTON && !e->pressed && by != r) {
        if (r->ready && inside) say(r, "move %.1f %.1f", e->x, e->y);
        const bool went = by && say_ordered(by, FT_SAY_RELEASE, FT_REMOTE_BUTTON | e->button, "button %u 0", e->button);
        wlr_log(WLR_INFO, "remote %d: button %u up at %.0f,%.0f (through the stream it went down on, %s)", r->index + 1,
                e->button, e->x, e->y, by ? "remote" : "gone");
        return went ? by->index : -1;
    }
    if (!r->ready) return -1;   // (its connection isn't up: nothing reaches its host)
    switch (e->type) {
        case FT_MOTION:
            say(r, "move %.1f %.1f", e->x, e->y);
            return -1;
        case FT_BUTTON: {
            if (inside) say_ordered(r, FT_SAY_OTHER, 0, "move %.1f %.1f", e->x, e->y);
            const bool went = say_ordered(r, e->pressed ? FT_SAY_PRESS : FT_SAY_RELEASE, FT_REMOTE_BUTTON | e->button,
                                          "button %u %d", e->button, e->pressed ? 1 : 0);
            wlr_log(WLR_INFO, "remote %d: button %u %s at %.0f,%.0f%s", r->index + 1, e->button, e->pressed ? "down" : "up", e->x,
                    e->y, went ? "" : " (went nowhere)");
            return went ? r->index : -1;
        }
        case FT_SCROLL:
            return say(r, "scroll %.3f %.3f", e->dx, e->dy) ? r->index : -1;
        default:
            return -1;
    }
}

// A press goes to a stream that takes input; a release goes wherever its press went (say_ordered).
static struct remote *key_to(int index, bool pressed) { return pressed ? input_to(index) : find(index); }

// A typing key's press brings the shared clipboard there, as "focus" does (ft-stream's g_clip.Focus): it
// keeps a place for the blur that brings it back too. A touch's key and someone else's don't.
bool ft_remote_key(int index, uint32_t code, bool pressed) {
    struct remote *r = key_to(index, pressed);
    if (!r) return false;
    char msg[32];
    return ordered(r, pressed ? FT_SAY_PRESS : FT_SAY_RELEASE, code, true, msg,
                   snprintf(msg, sizeof msg, "key %u %d", code, pressed ? 1 : 0));
}

// A lone Alt's F24 guard (`code` F24, pressed) takes the places its Alt's press kept for it (its press's and its
// release's), whoever's Alt it guards: the wearer's touch's, or someone of a Together room's (ft-screens makes
// theirs: peerinput.h).
static void guard_takes(struct remote *r, uint32_t code, bool pressed) {
    if (code == KEY_F24 && pressed)
        for (int k = 0, g; k < 2 && (g = down_at(r, FT_REMOTE_GUARD)) >= 0; ++k) forget_down(r, (unsigned)g);
}

// A modifier's press that finds no room is turned away quietly: the touch presses it again each step until
// there is (compositor.c's touch_step), and that's no error each tick.
bool ft_remote_touch_key(int index, uint32_t code, bool pressed) {
    struct remote *r = key_to(index, pressed);
    if (!r) return false;
    if (pressed && code != KEY_F24 && !press_fits(r, code, false)) {
        wlr_log(WLR_DEBUG, "remote %d: no room for the touch's key %u yet", r->index + 1, code);
        return false;
    }
    guard_takes(r, code, pressed);
    return say_ordered(r, pressed ? FT_SAY_PRESS : FT_SAY_RELEASE, code, "key %u %d touch", code, pressed ? 1 : 0);
}

// Typing's focus keeps one place, for its blur, from the first "focus" until the blur. A click after that
// says it again if it can go now (ft-stream's clipboard acts once), keeping no place: each used to keep
// another, and after a queue's worth of clicks every key's press there went nowhere until typing left.
void ft_remote_focus(int index) {
    struct remote *r = find(index);
    if (!r) return;
    if (down_at(r, FT_REMOTE_FOCUS) >= 0) say(r, "focus");
    else say_ordered(r, FT_SAY_PRESS, FT_REMOTE_FOCUS, "focus");
}

// Every key there comes up but those kept, the pad goes and the clipboard comes back: their places in the
// queue are the blur's (a blur that lets go of nothing needs one nobody keeps).
void ft_remote_blur(int index, const uint32_t *keep, unsigned n) {
    struct remote *r = find(index);
    if (!r || r->fd < 0) return;
    char msg[FT_REMOTE_QUEUED] = "blur";
    for (unsigned i = 0, at = 4; i < n && at < sizeof msg - 12; ++i)
        at += (unsigned)snprintf(msg + at, sizeof msg - at, "%s %u", i ? "" : " keep", keep[i]);
    for (unsigned i = r->n_down; i-- > 0;) {
        // (ft-stream's buttons stay down; the guard's places stay with a kept Alt: unguard)
        bool kept = (r->down[i] & FT_REMOTE_BUTTON) != 0 || r->down[i] == FT_REMOTE_GUARD;
        for (unsigned k = 0; k < n && !kept; ++k) kept = r->down[i] == keep[k];
        if (!kept) forget_down(r, i);
    }
    unguard(r);
    if (!put(r, msg, (int)strlen(msg), 0))
        wlr_log(WLR_ERROR, "remote %d: its socket has had no room for %u messages, \"%s\" dropped", r->index + 1, r->queued, msg);
}

void ft_remote_pad(int index, const char *msg) {
    struct remote *r = key_to(index, strcmp(msg, "pad off") != 0);
    if (!r) return;
    unsigned b;
    int lt, rt, lx, ly, rx, ry;
    if (strcmp(msg, "pad off") == 0) {
        say_ordered(r, FT_SAY_RELEASE, FT_REMOTE_PAD, "pad off");
    } else if (sscanf(msg, "pad %x %d %d %d %d %d %d", &b, &lt, &rt, &lx, &ly, &rx, &ry) == 7) {
        // the host gets a pad with the first, and keeps it till "pad off": that keeps a place for it
        const bool had = down_at(r, FT_REMOTE_PAD) >= 0;
        if ((had || room(r) >= 1) && say(r, "pad %x %d %d %d %d %d %d", b, lt, rt, lx, ly, rx, ry) && !had)
            r->down[r->n_down++] = FT_REMOTE_PAD;
    }
}

// --- input from someone else of a Together room (remote.h)

static struct remote *peer_stream(int index) {
    struct remote *r = find(index);
    return r && !is_peer(r) && r->fd >= 0 ? r : NULL;
}
static struct remote *peer_input(int index, bool pressed) {
    struct remote *r = peer_stream(index);
    return r && (r->ready || !pressed) ? r : NULL;   // (a release goes where its press went: say_ordered)
}

bool ft_remote_peer_size(int index, int *width, int *height) {
    const struct remote *r = peer_stream(index);
    if (!r) return false;
    *width = r->have_ring ? r->ring[0].width : r->width, *height = r->have_ring ? r->ring[0].height : r->height;
    return true;
}

void ft_remote_peer_event(const struct ft_event *e) {
    struct remote *r = peer_input(e->screen, e->type != FT_BUTTON || e->pressed);
    if (!r) return;
    if (e->type == FT_MOTION) say(r, "move %.1f %.1f", e->x, e->y);
    if (e->type == FT_BUTTON) {
        if (r->ready) say_ordered(r, FT_SAY_OTHER, 0, "move %.1f %.1f", e->x, e->y);
        say_ordered(r, e->pressed ? FT_SAY_PRESS : FT_SAY_RELEASE, FT_REMOTE_BUTTON | e->button, "button %u %d", e->button,
                    e->pressed ? 1 : 0);
        wlr_log(WLR_INFO, "remote %d: someone else's button %u %s at %.0f,%.0f", r->index + 1, e->button, e->pressed ? "down" : "up", e->x, e->y);
    } else if (e->type == FT_SCROLL) {
        say(r, "scroll %.3f %.3f", e->dx, e->dy);
    }
}

// Their F24 is the guard ft-screens makes for their lone touch Alt: marked so, in the places their Alt kept.
bool ft_remote_peer_key(int index, uint32_t code, bool pressed) {
    struct remote *r = peer_input(index, pressed);
    if (!r) return false;
    guard_takes(r, code, pressed);
    return say_ordered(r, pressed ? FT_SAY_PRESS : FT_SAY_RELEASE, code, "peerkey %u %d%s", code, pressed ? 1 : 0,
                       code == KEY_F24 ? " touch" : "");
}

bool ft_remote_held(void) {
    for (int b = 0; b < 8; ++b)
        if (g_pressed_on[b] >= 0) return true;
    return false;
}

void ft_remote_tick(void) {
    static const char *const names[] = {"hidden", "view", "focused"};  // enum ft_attention
    const uint32_t t = now_ms();
    for (int i = 0; i < FT_REMOTE_MAX; ++i) {
        struct remote *r = &g_remotes[i];
        if (r->pid > 0 && r->quit_at && (int32_t)(t - r->quit_at) >= FT_REMOTE_QUIT_MS) {
            // It didn't end: what waits on it (host_busy) would wait for good.
            wlr_log(WLR_ERROR, "remote %d: ft-stream (pid %d) didn't end in %.1f s, killing it", r->index + 1, r->pid,
                    FT_REMOTE_QUIT_MS / 1000.0);
            kill(r->pid, SIGKILL);
            r->quit_at = 0;
        }
        if (r->used && r->restart_at && (int32_t)(t - r->restart_at) >= 0 && r->pid == 0 && r->fd < 0 &&
            !host_busy(r) && !start_stream(r))
            schedule_restart(r);
        if (!r->used || r->fd < 0) continue;
        const enum ft_attention a = ft_vr_screen_attention(r->index);
        if ((int)a == r->attention) continue;
        if (say(r, "attention %s", names[a])) r->attention = (int)a;   // (else again next tick)
    }
}

// A window panel whose window closed on the host ("lost 404 no window 0x..."): the host
// gives a window a new address each time, so that one never comes back. Its panel goes
// instead of asking every 5 minutes; `ft-layout window list` forgets it.
static bool window_gone(const struct remote *r) {
    return !strncmp(r->app, "window:", 7) && !strncmp(r->state, "lost 404 no window 0x", 21);
}

// The panel goes, its textures after it; the remote keeps its pid until the exit is reaped. `end`: as
// stop_stream's.
static void drop(struct remote *r, bool end) {
    stop_stream(r, end);
    ft_vr_screen_destroy(r->index);
    forget_ring(r);
    r->used = false;
    r->restart_at = 0;
}

bool ft_remote_child(pid_t pid, int status) {
    for (int i = 0; i < FT_REMOTE_MAX; ++i) {
        struct remote *r = &g_remotes[i];
        if (r->pid != pid) continue;
        r->pid = 0;
        r->quit_at = 0;
        if (WIFEXITED(status)) wlr_log(WLR_INFO, "remote %d: ft-stream exited (%d)", r->index + 1, WEXITSTATUS(status));
        else wlr_log(WLR_INFO, "remote %d: ft-stream killed (signal %d)", r->index + 1, WTERMSIG(status));
        if (r->fd >= 0) readable(r->fd, 0, r);  // what it said last ("lost 404 ...") is the back-off's
        disconnect(r);
        if (r->used && window_gone(r)) {
            drop(r, false);
            wlr_log(WLR_INFO, "remote %d: its window closed on the host, the panel goes", r->index + 1);
        } else if (r->used && !r->restart_at) {
            schedule_restart(r);
        }
        return true;
    }
    return false;
}

// Names, addresses and app ids go to ft-stream's command line: letters, digits and a few
// marks only (a display's device id is {GUID}).
static bool plain(const char *s, const char *extra) {
    if (!*s) return false;
    for (; *s; ++s)
        if (!((*s >= 'a' && *s <= 'z') || (*s >= 'A' && *s <= 'Z') || (*s >= '0' && *s <= '9') || strchr(extra, *s)))
            return false;
    return true;
}

bool ft_remote_command(const char *cmd, char *reply, int size) {
    if (strcmp(cmd, "remotes") == 0) {
        int n = 0;
        for (int i = 0; i < FT_REMOTE_MAX; ++i) n += g_remotes[i].used;
        int at = snprintf(reply, size, "ok %d", n);
        for (int i = 0; i < FT_REMOTE_MAX && at < size; ++i) {
            const struct remote *r = &g_remotes[i];
            if (!r->used) continue;
            char state[32];
            sscanf(r->state, "%31s", state);
            at += snprintf(reply + at, size - at, " %d:%s:%s:%dx%d", r->index + 1, r->client, state,
                           r->have_ring ? r->ring[0].width : r->width, r->have_ring ? r->ring[0].height : r->height);
        }
        return true;
    }
    int number;
    char word[16];
    if (sscanf(cmd, "remote %d %15s", &number, word) != 2) return false;
    if (number < FT_REMOTE_FIRST || number >= FT_REMOTE_FIRST + FT_REMOTE_MAX) {
        snprintf(reply, size, "error remote screens are %d to %d", FT_REMOTE_FIRST, FT_REMOTE_FIRST + FT_REMOTE_MAX - 1);
        return true;
    }
    const int index = number - 1;
    struct remote *r = find(index);
    if (strcmp(word, "stop") == 0) {
        // "stop again": ft-layout starts it over at once (a host's or a route's new settings)
        const bool again = strstr(cmd, " stop again") != NULL;
        if (!r) return snprintf(reply, size, "error no remote screen %d", number), true;
        drop(r, !again);
        wlr_log(WLR_INFO, "remote %d: stopped%s", number, again ? " to start over" : "");
        return snprintf(reply, size, "ok"), true;
    }
    if (strcmp(word, "info") == 0) {
        // Its stream's whole state ("lost can't connect"), for Remote Displays.
        if (!r) return snprintf(reply, size, "error no remote screen %d", number), true;
        return snprintf(reply, size, "ok %s", r->state), true;
    }
    if (strcmp(word, "scale") == 0) {
        double scale;
        char *end;
        const char *at = strstr(cmd, " scale") + 6;
        scale = strtod(at, &end);
        int w = 0, h = 0, used = 0;
        const char *rest = end;
        if (sscanf(rest, " %dx%d%n", &w, &h, &used) == 2 && w > 0 && h > 0) rest += used;
        const bool answer = strcmp(rest, " answer") == 0;
        if (end == at || (*rest && !answer) || !(scale >= 0 && scale <= 4))
            return snprintf(reply, size, "error remote <N> scale <0 to 4> [<W>x<H>] [answer]"), true;
        if (!r) return snprintf(reply, size, "error no remote screen %d", number), true;
        ft_vr_remote_scale(index, scale, w, h, answer);
        return snprintf(reply, size, "ok"), true;
    }
    const bool peer = strcmp(word, "peer") == 0;
    if (strcmp(word, "start") != 0 && !peer) return snprintf(reply, size, "error remote <N> start|peer|stop|info|scale"), true;
    if (!g_vr) return snprintf(reply, size, "error no SteamVR (--no-vr)"), true;
    // (a room's panel still starts: the others in the room go on, and it carries no PC's sound)
    if (g_away && !peer) return snprintf(reply, size, "error the headset is off: it starts when the headset is back on"), true;
    struct remote c = {0};
    int label_at = 0, panel = -1;
    bool restored = false;  // its panel is back where it was before a stop (vr.cpp, Parked)
    if (peer) {
        if (sscanf(cmd, "remote %*d peer %d %dx%d %lf %n", &panel, &c.width, &c.height, &c.metres, &label_at) != 4 ||
            panel < 0 || panel > 255)
            return snprintf(reply, size, "error remote <N> peer <panel> <W>x<H> <metres> [label]"), true;
        snprintf(c.client, sizeof c.client, "peer-%d", panel);
        snprintf(c.app, sizeof c.app, "peer:%d", panel);
    } else if (sscanf(cmd, "remote %*d start %63s %63s %191s %dx%d %d %d %lf %n", c.client, c.host, c.app, &c.width,
                      &c.height, &c.fps, &c.bitrate, &c.metres, &label_at) != 8) {
        return snprintf(reply, size, "error remote <N> start <client> <host> <app> <W>x<H> <fps> <kbit/s> <metres> [key=APP] [label]"), true;
    } else if (!plain(c.client, "._-") || !plain(c.host, ".:-") || !plain(c.app, strncmp(c.app, "apple:", 6) ? "{}._:-" : "{}._:@-") || !strncmp(c.app, "peer:", 5)) {
        return snprintf(reply, size, "error client, host or app has other characters"), true;
    }
    const bool apple = !strncmp(c.app, "apple:", 6);
    const bool rate = peer || (c.fps >= 1 && c.fps <= 240 && c.bitrate >= 0 && c.bitrate <= 500000);   // a room's panel has its sender's
    if (c.width < 64 || c.height < 64 || c.width > 8192 || c.height > 8192 || !rate || !(c.metres >= 0.15 && c.metres <= 20))
        return snprintf(reply, size, "error size, fps, bitrate or width out of range"), true;
    if (!peer && label_at && !strncmp(cmd + label_at, "key=", 4)) {   // a PC window's app: its tile memory's key
        const char *k = cmd + label_at + 4;
        const int n = (int)strcspn(k, " ");
        char app[64] = "";
        if (n < (int)sizeof app) memcpy(app, k, (size_t)n), app[n] = 0;
        if (plain(app, "._-")) snprintf(c.key, sizeof c.key, "app:%s", app);
        label_at += 4 + n;
        while (cmd[label_at] == ' ') ++label_at;
    }
    snprintf(c.label, sizeof c.label, "%s", label_at && cmd[label_at] ? cmd + label_at : c.client);
    const bool same = r && !strcmp(r->client, c.client) && !strcmp(r->host, c.host) && !strcmp(r->app, c.app) &&
                      r->width == c.width && r->height == c.height && r->fps == c.fps && r->bitrate == c.bitrate;
    if (same) return snprintf(reply, size, "ok running"), true;
    if (!r) {
        for (int i = 0; i < FT_REMOTE_MAX && !r; ++i)
            if (!g_remotes[i].used && g_remotes[i].pid == 0) r = &g_remotes[i];
        if (!r) return snprintf(reply, size, "error too many remote screens"), true;
        if (!ft_vr_remote_create(index, c.label, c.metres, &restored))
            return snprintf(reply, size, "error SteamVR made no panel (too many overlays?)"), true;
        *r = (struct remote){.used = true, .index = index, .fd = -1, .shown = -1, .attention = -1};
    } else {
        stop_stream(r, false);  // new settings: it starts over once the old one has gone
    }
    memcpy(r->client, c.client, sizeof r->client);
    memcpy(r->host, c.host, sizeof r->host);
    memcpy(r->app, c.app, sizeof r->app);
    memcpy(r->label, c.label, sizeof r->label);
    memcpy(r->key, c.key, sizeof r->key);
    ft_vr_remote_named(index, r->host, *r->key ? r->key : r->app);   // (a new slot, or new settings on this one)
    r->width = c.width, r->height = c.height, r->fps = c.fps, r->bitrate = c.bitrate, r->metres = c.metres;
    if (peer && !*g_peerpanel) return snprintf(reply, size, "error no ft-peerpanel (together/build, or $FT_PEERPANEL)"), true;
    if (apple && !*g_appless) return snprintf(reply, size, "error no ft-appless next to ft-screens (or $FT_APPLESS)"), true;
    if (!peer && !apple && !*g_stream) return snprintf(reply, size, "error no ft-stream next to ft-screens (or $FT_STREAM)"), true;
    char log[PATH_MAX];
    log_path(r, log, sizeof log);
    const int f = open(log, O_WRONLY | O_CREAT | O_TRUNC | O_NOFOLLOW | O_CLOEXEC, 0600);  // a fresh log
    if (f >= 0) close(f);
    // ft_remote_tick starts it: when its host is free, and once an old stream's exit is reaped
    // (its own, or another slot's for this display: host_busy).
    r->restart_at = now_ms() | 1;
    snprintf(r->state, sizeof r->state, "queued");
    return snprintf(reply, size, restored ? "ok restored" : "ok"), true;
}
