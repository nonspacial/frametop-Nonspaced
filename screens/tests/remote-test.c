// screens/remote.c, offline: a display never has two ft-streams, and a host does one stream
// operation at a time. The real remote.c runs with SteamVR stubbed; this program is also the
// ft-stream it starts ($FT_STREAM): it says it's live, and asked to end it takes 300 ms to go
// (Disconnect Monitor), or with the app "hang" it ignores SIGTERM. It notes the "focus" and
// "blur" it's told (the shared clipboard's moments), and each "move" and "leave" (the pointer
// coming onto its panel and going). With the app window:0x1 the host has no
// such window, with window:0x2 it's full: either way it says why and ends. window:0x3 goes live
// and ends 100 ms later (its window closed on the host). With the app "slow" it takes input 200 ms in
// ("input", as Moonlight's connection comes up) and shows its first picture 200 ms after that; with
// "connecting" it never takes input; with "stall" it reads nothing for its first 400 ms (its socket fills),
// and notes each key's press and release with its code; "ring" is "stall" with a ring of three buffers,
// whose pictures it shows 150 ms in, and it notes each buffer given back. It connects to nothing.
// And it is the ft-peerpanel remote.c starts for a panel of a Together room ($FT_PEERPANEL):
// the same, with "room" (or the room's socket it was given) for its host.
// Built by `just test-c` (justfile): remote.c with -DFT_REMOTE_QUIT_MS=600, so the SIGKILL comes soon, and
// -DFT_REMOTE_QUEUE=8, so a few keys fill the queue of what its socket had no room for.
#define _GNU_SOURCE
#include <limits.h>
#include <linux/input-event-codes.h>
#include <poll.h>
#include <signal.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/socket.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

#include "remote.h"

int ft_vr_modifiers(uint32_t f, uint64_t *o, int m) { (void)f, (void)o, (void)m; return 0; }
// The order the stream-live hooks ran in, all three on one line: "R101 " an input boundary
// (ft_screens_remote_reset, by number), "L100 " the live hook (ft_vr_remote_live, by index), "P100 " a picture
// (ft_vr_screen_present, by index: what a row shown again waits for, vrhideslide.cpp's slidewait)
static char g_order[512];
static void order(char what, int n) {
    const size_t at = strlen(g_order);
    if (at + 8 < sizeof g_order) snprintf(g_order + at, sizeof g_order - at, "%c%d ", what, n);
}
bool ft_vr_screen_present(int i, const void *k, const struct ft_dmabuf *b) { (void)k, (void)b, order('P', i); return true; }
void ft_vr_forget(const void *k) { (void)k; }
enum ft_attention ft_vr_screen_attention(int i) { (void)i; return FT_HIDDEN; }
static int g_destroyed;
void ft_vr_screen_destroy(int i) { (void)i, ++g_destroyed; }
bool ft_vr_remote_create(int i, const char *l, double m, bool *r) { (void)i, (void)l, (void)m; *r = false; return true; }
static char g_named[256];   // the last ft_vr_remote_named: "INDEX HOST APP" (the index is the number - 1)
void ft_vr_remote_named(int i, const char *h, const char *a) { snprintf(g_named, sizeof g_named, "%d %s %s", i, h, a); }
static char g_live[64];     // each ft_vr_remote_live: "INDEX " (a PC monitor's stream gone live: its centre asked, #50)
void ft_vr_remote_live(int i) { snprintf(g_live + strlen(g_live), sizeof g_live - strlen(g_live), "%d ", i); order('L', i); }

// compositor.c's hook (ft_screens_remote_reset): each index it was told of, in order, as "101 102 ..."
static char g_resets[256];
void ft_screens_remote_reset(int i) {
    const size_t at = strlen(g_resets);
    snprintf(g_resets + at, sizeof g_resets - at, "%s%d", at ? " " : "", i + 1);
    order('R', i + 1);
}

static char g_scaled[64];   // the last ft_vr_remote_scale: "INDEX SCALE WxH", "!" for an answer
void ft_vr_remote_scale(int i, double s, int w, int h, bool a) { snprintf(g_scaled, sizeof g_scaled, "%d %g %dx%d%s", i, s, w, h, a ? "!" : ""); }

static char g_log[PATH_MAX];

static long ms(void) {
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return t.tv_sec * 1000 + t.tv_nsec / 1000000;
}

static void note(const char *what, int pid, const char *host, const char *app) {
    FILE *f = fopen(g_log, "a");
    fprintf(f, "%s %d %s %s %ld\n", what, pid, host, app, ms());
    fclose(f);
}

// --- the fake ft-stream: ARGV as start_stream gives it ---
static volatile sig_atomic_t g_term;
static void on_term(int s) { (void)s, g_term = 1; }

static int fake_stream(const char *host, const char *app) {
    note("start", getpid(), host, app);
    if (!strncmp(app, "window:", 7)) {  // as ft-stream does when the host's open fails
        const char *why = !strcmp(app, "window:0x1") ? "state lost 404 no window 0x1" : "state lost 503 at most 4 windows";
        send(3, why, strlen(why), MSG_NOSIGNAL);
        return 1;
    }
    if (!strcmp(app, "window:0x3")) {
        send(3, "state live via network", 22, MSG_NOSIGNAL);
        usleep(100000);
        note("exit", getpid(), host, app);
        return 1;
    }
    if (!strcmp(app, "hang")) signal(SIGTERM, SIG_IGN), alarm(10);  // gone in the end, even if nothing kills it
    else signal(SIGTERM, on_term);
    // "display:slow" and "display:ring": a PC monitor's stream (ft_vr_remote_live's) that does as "slow" or "ring"
    const char *kind = !strncmp(app, "display:", 8) ? app + 8 : app;
    const bool slow = !strcmp(kind, "slow"), ring = !strcmp(kind, "ring"), stall = !strcmp(kind, "stall") || ring;
    if (slow) {   // (what ft-screens says meanwhile waits in the socket, as it would for ft-stream's connection)
        send(3, "state connecting", 16, MSG_NOSIGNAL);
        usleep(200000);
        send(3, "input", 5, MSG_NOSIGNAL);
        usleep(200000);
    }
    if (!strcmp(app, "connecting")) send(3, "state connecting", 16, MSG_NOSIGNAL);
    else send(3, "state live via network", 22, MSG_NOSIGNAL);
    if (ring) {   // three buffers (any fds do: the panel is a stub), then a picture in each
        int fds[3];
        for (int i = 0; i < 3; ++i) fds[i] = memfd_create("ring", 0);
        char control[CMSG_SPACE(sizeof fds)] = {0};
        char words[] = "buffers 64 64 34324241 0 0 256";
        struct iovec iov = {words, sizeof words - 1};
        struct msghdr m = {.msg_iov = &iov, .msg_iovlen = 1, .msg_control = control, .msg_controllen = sizeof control};
        struct cmsghdr *c = CMSG_FIRSTHDR(&m);
        c->cmsg_level = SOL_SOCKET, c->cmsg_type = SCM_RIGHTS, c->cmsg_len = CMSG_LEN(sizeof fds);
        memcpy(CMSG_DATA(c), fds, sizeof fds);
        sendmsg(3, &m, MSG_NOSIGNAL);
        usleep(150000);
        for (int i = 0; i < 3; ++i) {
            char f[16];
            send(3, f, (size_t)snprintf(f, sizeof f, "frame %d", i), MSG_NOSIGNAL);
            usleep(30000);
        }
        usleep(160000);
    } else if (stall) {
        usleep(400000);
    }
    bool open = true;
    while (!g_term) {
        // A short wait, not pause(): a SIGTERM just before it would be missed.
        struct pollfd p = {open ? 3 : -1, POLLIN, 0};
        if (poll(&p, 1, 20) <= 0) continue;
        char m[256];
        const ssize_t n = recv(3, m, sizeof m - 1, 0);
        if (n <= 0) {
            open = false;
            continue;
        }
        m[n] = 0;
        unsigned code;
        int down;
        if (!strcmp(m, "focus") || !strcmp(m, "blur") || !strcmp(m, "leave")) note(m, getpid(), host, app);
        else if (!strcmp(m, "blur keep 42 56")) note("Blur", getpid(), host, app);   // (the touch modifiers it keeps)
        else if (stall && sscanf(m, "key %u %d", &code, &down) == 2) {   // "~d42": key 42 down
            char w[16];
            snprintf(w, sizeof w, "~%c%u", down ? 'd' : 'u', code);
            note(w, getpid(), host, app);
        } else if (stall && sscanf(m, "peerkey %u %d", &code, &down) == 2) {   // "~D42": someone else's key 42 down
            char w[16];
            snprintf(w, sizeof w, "~%c%u", down ? 'D' : 'U', code);
            note(w, getpid(), host, app);
        } else if (ring && sscanf(m, "release %u", &code) == 1) {   // "~R0": buffer 0 given back
            char w[16];
            snprintf(w, sizeof w, "~R%u", code);
            note(w, getpid(), host, app);
        }
        else if (!strncmp(m, "move ", 5)) { if (!stall) note("move", getpid(), host, app); }
        else if (!strncmp(m, "button ", 7)) note(m[n - 1] == '1' ? "press" : "raise", getpid(), host, app);
        else if (!strncmp(m, "scroll ", 7)) note("scroll", getpid(), host, app);
        else if (!strncmp(m, "key ", 4) && strstr(m, " touch")) note("tkey", getpid(), host, app);   // (a touch modifier's)
        else if (!strncmp(m, "key ", 4)) note("key", getpid(), host, app);
        else if (!strncmp(m, "peerkey ", 8)) note("Key", getpid(), host, app);
        else if (!strcmp(m, "quit")) note("quit", getpid(), host, app);   // (to start over)
        else if (!strcmp(m, "quit end")) note("Quit", getpid(), host, app);   // (its panel goes)
    }
    // what came before the SIGTERM it read too, as ft-stream does on its way out
    for (char m[256]; open;) {
        const ssize_t n = recv(3, m, sizeof m - 1, MSG_DONTWAIT);
        if (n <= 0) break;
        m[n] = 0;
        if (!strcmp(m, "quit") || !strcmp(m, "quit end")) note(m[4] ? "Quit" : "quit", getpid(), host, app);
    }
    note("term", getpid(), host, app);
    usleep(300000);  // its Disconnect Monitor
    note("exit", getpid(), host, app);
    return 0;
}

// --- ft-screens' side ---
static struct wl_event_loop *g_loop;

static void run(int how_long) {
    const long until = ms() + how_long;
    while (ms() < until) {
        wl_event_loop_dispatch(g_loop, 10);
        ft_remote_tick();
        int status;
        pid_t pid;
        while ((pid = waitpid(-1, &status, WNOHANG)) > 0) {
            ft_remote_child(pid, status);
            note(WIFSIGNALED(status) ? "killed" : "reaped", pid, "-", "-");
        }
    }
}

static void cmd(const char *fmt, ...) __attribute__((format(printf, 1, 2)));
static void cmd(const char *fmt, ...) {
    char c[256], reply[256] = "";
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(c, sizeof c, fmt, ap);
    va_end(ap);
    if (!ft_remote_command(c, reply, sizeof reply) || strncmp(reply, "ok", 2)) {
        fprintf(stderr, "%s -> %s\n", c, reply);
        exit(2);
    }
}

static void start(int n, const char *host, const char *app, int fps) {
    cmd("remote %d start frame %s %s 1920x1080 %d 0 1.0 test", n, host, app, fps);
}

// What the log says, in order: each ft-stream (by pid) with its host, app and times.
struct proc {
    int pid;
    char host[64], app[64];
    long start, term, gone;  // 0: not yet
    bool killed;
    // f: focus, b: blur, B: a blur keeping Shift and Alt, m: move, l: leave, p and r: a button
    // pressed and raised, s: scroll, k: key, K: peerkey, t: a touch modifier's key, in order
    char said[32];
    // how it was asked to end: q "quit" (to start over), Q "quit end" (its panel goes), 0 neither
    char quit;
    // The "stall" and "ring" apps' keys and buffers given back, in order: "d42 u42 R0 "
    char wire[256];
};
static struct proc g_procs[16];
static int g_nprocs;

static struct proc *proc_of(int pid) {
    for (int i = 0; i < g_nprocs; ++i)
        if (g_procs[i].pid == pid) return &g_procs[i];
    return NULL;
}

static const char *spaced(const char *word) {
    static char s[20];
    snprintf(s, sizeof s, " %s ", word);
    return s;
}

static void read_log(void) {
    g_nprocs = 0;
    FILE *f = fopen(g_log, "r");
    char what[16], host[64], app[64];
    int pid;
    long t;
    while (f && fscanf(f, "%15s %d %63s %63s %ld", what, &pid, host, app, &t) == 5) {
        struct proc *p = proc_of(pid);
        if (!strcmp(what, "start") && !p && g_nprocs < 16) {
            p = &g_procs[g_nprocs++];
            *p = (struct proc){.pid = pid, .start = t};
            snprintf(p->host, sizeof p->host, "%s", host), snprintf(p->app, sizeof p->app, "%s", app);
        } else if (p && !strcmp(what, "term")) p->term = t;
        else if (p && (!strcmp(what, "reaped") || !strcmp(what, "killed"))) p->gone = t, p->killed = what[0] == 'k';
        else if (p && what[0] == '~' && strlen(p->wire) + strlen(what) < sizeof p->wire - 1)
            strcat(strcat(p->wire, what + 1), " ");
        else if (p && (!strcmp(what, "quit") || !strcmp(what, "Quit"))) p->quit = what[0];
        else if (p && strstr(" focus blur Blur move leave press raise scroll key Key tkey ", spaced(what)) &&
                 strlen(p->said) < sizeof p->said - 1)
            p->said[strlen(p->said)] = what[0];
    }
    if (f) fclose(f);
}

// One scenario in a process of its own, so g_remotes starts empty: 0 when it held.
typedef bool (*scenario)(void);
// Whether an ft-stream started after "down" in the log (ft_remote_shutdown).
static bool started_after_shutdown(void) {
    FILE *f = fopen(g_log, "r");
    char what[16], host[64], app[64];
    int pid;
    long t;
    bool down = false, started = false;
    while (f && fscanf(f, "%15s %d %63s %63s %ld", what, &pid, host, app, &t) == 5) {
        if (!strcmp(what, "down")) down = true;
        else if (down && !strcmp(what, "start")) started = true;
    }
    if (f) fclose(f);
    return started;
}

static bool check(const char *name, scenario s) {
    fflush(stdout);
    const pid_t pid = fork();
    if (pid == 0) {
        g_loop = wl_event_loop_create();
        ft_remote_init(g_loop, true);
        bool ok = s();
        ft_remote_shutdown();
        note("down", 0, "-", "-");
        run(1500);
        if (started_after_shutdown()) {  // it would outlive ft-screens
            fprintf(stderr, "  an ft-stream started after ft_remote_shutdown\n");
            ok = false;
        }
        _exit(ok ? 0 : 1);
    }
    int status;
    waitpid(pid, &status, 0);
    const bool ok = WIFEXITED(status) && WEXITSTATUS(status) == 0;
    printf("%s: %s\n", name, ok ? "ok" : "FAILED");
    return ok;
}

#define EXPECT(c)                                                     \
    do {                                                              \
        if (!(c)) return fprintf(stderr, "  not so: %s\n", #c), false; \
    } while (0)

// Stopped and started again at once (ft-layout's route change, Connected off and on): the new
// ft-stream waits for the old one's exit.
static bool stop_start(void) {
    start(101, "192.0.2.7", "display:X", 60);
    run(300);
    cmd("remote 101 stop");
    start(101, "192.0.2.7", "display:X", 60);
    run(1200);
    read_log();
    EXPECT(g_nprocs == 2);
    EXPECT(g_procs[0].term && g_procs[0].gone && !g_procs[0].killed);
    EXPECT(g_procs[1].start >= g_procs[0].gone);
    return true;
}

// New settings in one command: the same slot starts over once the old one has gone.
static bool new_settings(void) {
    start(101, "192.0.2.7", "display:X", 60);
    run(300);
    start(101, "192.0.2.7", "display:X", 30);
    run(1200);
    read_log();
    EXPECT(g_nprocs == 2);
    EXPECT(g_procs[1].start >= g_procs[0].gone);
    return true;
}

// Its dashboard tile's key is what it shows: named once the slot is filled in (it was "?/?" when
// read before, 2026-11-16), and again when new settings point it at another display.
static bool named(void) {
    start(101, "192.0.2.7", "display:X", 60);
    EXPECT(!strcmp(g_named, "100 192.0.2.7 display:X"));
    start(101, "192.0.2.7", "display:Y", 60);
    EXPECT(!strcmp(g_named, "100 192.0.2.7 display:Y"));
    return true;
}

// A PC monitor's stream gone live says so once (its PC's centre panel asked again if unknown: #50);
// a window's or a Mac's doesn't.
static bool live(void) {
    start(101, "192.0.2.7", "display:X", 60);
    start(102, "192.0.2.8", "monitor", 60);
    start(103, "192.0.2.9", "window:0x3", 60);
    run(400);
    EXPECT(strstr(g_live, "100 ") && strstr(g_live, "101 ") && !strstr(g_live, "102 "));
    EXPECT(strlen(g_live) == strlen("100 101 "));   // once each while live
    return true;
}

// A PC monitor's stream going live runs the three hooks in one order: its input boundary first (what
// ft-screens holds there goes from then on, the touch's owed keys reset), then the live hook (its PC's centre
// panel asked if still unknown, #50), and only then its pictures (a row shown again while it waited opens on
// the first one, #23's slidewait). One that takes input before it's live ("input", as Moonlight's connection
// comes up) has its boundary there: a touch's key pressed meanwhile stays held through "live", and live
// itself resets nothing again. Going live again after a restart runs them again, in the same order.
static bool monitor_live(void) {
    start(101, "192.0.2.7", "display:slow", 60);
    start(102, "192.0.2.8", "display:ring", 60);
    run(100);                                   // 102: live, its buffers on their way; 101: connecting
    EXPECT(!strncmp(g_order, "R102 L101 ", 10));   // (102 = index 101: its boundary, then its live hook)
    ft_remote_touch_key(100, 42, true);         // 101 isn't up yet: nowhere
    run(250);                                   // 101's "input"
    EXPECT(strstr(g_order, "R101 ") && !strstr(g_order, "L100 "));
    ft_remote_touch_key(100, 42, true);         // the touch presses its own again, now it goes
    run(300);                                   // 101's "state live"; 102's pictures
    const char *r102 = strstr(g_order, "R102 "), *l101 = strstr(g_order, "L101 "), *p101 = strstr(g_order, "P101 ");
    const char *r101 = strstr(g_order, "R101 "), *l100 = strstr(g_order, "L100 ");
    EXPECT(r102 && l101 && p101 && r102 < l101 && l101 < p101);   // boundary, live, then the first picture
    EXPECT(r101 && l100 && r101 < l100 && !strstr(r101 + 5, "R101 "));   // live reset nothing held since "input"
    EXPECT(!strcmp(g_live, "101 100 "));         // once each
    ft_remote_touch_key(100, 42, false);        // its release goes
    run(100);
    cmd("remote 101 stop");
    run(800);
    read_log();
    const struct proc *slow = g_nprocs == 2 ? &g_procs[strcmp(g_procs[0].app, "display:slow") ? 1 : 0] : NULL;
    EXPECT(slow && !strcmp(slow->app, "display:slow") && !strcmp(slow->said, "tt"));
    // started again: the end's boundary, then the new stream's boundary and live hook, in order once more
    g_order[0] = 0, g_live[0] = 0;
    start(101, "192.0.2.7", "display:X", 60);
    run(200);
    EXPECT(!strcmp(g_order, "R101 L100 ") && !strcmp(g_live, "100 "));
    return true;
}

// Another display of the host waits while one of the host's streams releases its Remote Monitor.
static bool same_host(void) {
    start(101, "192.0.2.7", "display:X", 60);
    start(102, "192.0.2.7", "display:Y", 60);
    run(300);
    cmd("remote 101 stop");
    start(103, "192.0.2.7", "display:Z", 60);
    run(1200);
    read_log();
    EXPECT(g_nprocs == 3);
    EXPECT(!strcmp(g_procs[2].app, "display:Z") && g_procs[2].start >= g_procs[0].gone);
    EXPECT(!g_procs[1].term);  // the other display streams on
    return true;
}

// Another host's display doesn't wait for it.
static bool other_host(void) {
    start(101, "192.0.2.7", "display:X", 60);
    run(300);
    cmd("remote 101 stop");
    start(102, "192.0.2.8", "display:X", 60);
    run(1200);
    read_log();
    EXPECT(g_nprocs == 2);
    EXPECT(g_procs[1].start < g_procs[0].gone);
    return true;
}

// An ft-stream that ignores SIGTERM is killed after FT_REMOTE_QUIT_MS, and then the new one starts.
static bool hung(void) {
    start(101, "192.0.2.7", "hang", 60);
    run(300);
    const long stopped = ms();
    cmd("remote 101 stop");
    start(101, "192.0.2.7", "display:X", 60);
    run(FT_REMOTE_QUIT_MS + 1000);
    read_log();
    EXPECT(g_nprocs == 2);
    EXPECT(g_procs[0].killed && g_procs[0].gone - stopped >= FT_REMOTE_QUIT_MS);
    EXPECT(g_procs[1].start >= g_procs[0].gone);
    return true;
}

// Typing going to a remote screen and leaving it reaches its ft-stream, and only its own.
static bool focus_blur(void) {
    start(101, "192.0.2.7", "display:X", 60);
    start(102, "192.0.2.8", "display:Y", 60);
    run(300);
    EXPECT(ft_remote_is(100) && ft_remote_is(101));
    ft_remote_focus(100);
    ft_remote_focus(100);  // every click says it
    run(100);
    ft_remote_blur(100, NULL, 0);
    ft_remote_focus(101);
    ft_remote_blur(101, (const uint32_t[]){42, 56}, 2);  // a touch's Shift and Alt stay down there
    ft_remote_focus(7);  // not a remote screen: nothing
    run(300);
    read_log();
    EXPECT(g_nprocs == 2);
    // Either may have logged its start first.
    const struct proc *x = !strcmp(g_procs[0].app, "display:X") ? &g_procs[0] : &g_procs[1];
    const struct proc *y = x == &g_procs[0] ? &g_procs[1] : &g_procs[0];
    EXPECT(!strcmp(x->app, "display:X") && !strcmp(y->app, "display:Y"));
    EXPECT(!strcmp(x->said, "ffb"));
    EXPECT(!strcmp(y->said, "fB"));
    return true;
}

// A touch modifier's key goes marked ("key 42 1 touch": no clipboard
// moment, ft-stream.cpp), and ft-screens hears when nothing it sent is down on a host any more: a stream
// going live (what came before it read went nowhere), and one ending (a stop, a drop, a restart).
static bool touch_keys_and_resets(void) {
    start(101, "192.0.2.7", "display:X", 60);
    run(300);
    EXPECT(!strcmp(g_resets, "101"));   // (live)
    ft_remote_touch_key(100, 42, true);
    ft_remote_key(100, 30, true);
    run(100);
    cmd("remote 101 stop");
    run(800);
    read_log();
    EXPECT(g_nprocs == 1 && !strcmp(g_procs[0].said, "tk"));
    EXPECT(!strcmp(g_resets, "101 101"));   // (its end)
    return true;
}

// Moonlight takes input before its first picture. ft-stream says so ("input"):
// ft-screens forgets what it held there then, not again as the picture comes (a touch's Shift pressed
// between the two was forgotten, and its release never sent), and before it no key goes there (it would
// reach the host after the reset, held by nobody).
static bool input_before_live(void) {
    start(101, "192.0.2.7", "slow", 60);
    run(100);                                   // connecting
    ft_remote_touch_key(100, 42, true);         // goes nowhere: its connection isn't up
    EXPECT(!strcmp(g_resets, ""));
    run(200);                                   // "input"
    EXPECT(!strcmp(g_resets, "101"));
    ft_remote_touch_key(100, 42, true);         // the touch presses its own again
    run(300);                                   // "state live": what's held there stays held
    EXPECT(!strcmp(g_resets, "101"));
    ft_remote_touch_key(100, 42, false);        // ...and its release goes
    run(100);
    cmd("remote 101 stop");
    run(800);
    read_log();
    EXPECT(g_nprocs == 1 && !strcmp(g_procs[0].said, "tt"));
    EXPECT(!strcmp(g_resets, "101 101"));       // (its end)
    return true;
}

// Issue #36: a key's press and release its socket has no room for wait, in order,
// and go as it has room; motion may go missing. Each press the host has down keeps a
// place for its release, one from before the socket filled too, so a new press goes missing once its
// release wouldn't find room, and so does the release of one that went missing (it took the place of the
// touch's Shift-up, and Shift stayed down on the host). FT_REMOTE_QUEUE is 8 here: Shift keeps one, and
// each press that waits two.
static bool full_socket(void) {
    start(101, "192.0.2.7", "stall", 60);
    run(100);
    ft_remote_touch_key(100, 42, true);   // goes at once
    struct ft_event e = {.type = FT_MOTION, .screen = 100, .x = 5, .y = 5};
    for (int i = 0; i < 20000; ++i) ft_remote_event(&e);   // (the socket fills: the rest go missing)
    for (uint32_t k = 30; k < 36; ++k) ft_remote_key(100, k, true);     // three wait, three go missing
    for (uint32_t k = 36; k-- > 30;) ft_remote_key(100, k, false);      // the missing three's releases go nowhere
    ft_remote_touch_key(100, 42, false);                                // ...so Shift's finds its place
    run(1200);
    read_log();
    EXPECT(g_nprocs == 1 && !strcmp(g_procs[0].wire, "d42 d30 d31 d32 u32 u31 u30 u42 "));
    return true;
}

// A button pressed on a live panel and released over one still connecting comes up
// through the stream it went down on, and nothing holds it after.
static bool release_where_pressed(void) {
    start(101, "192.0.2.7", "display:X", 60);
    start(102, "192.0.2.8", "connecting", 60);
    run(300);
    struct ft_event b = {.type = FT_BUTTON, .screen = 100, .x = 5, .y = 5, .button = BTN_LEFT, .pressed = true};
    ft_remote_event(&b);
    b.screen = 101, b.pressed = false;
    ft_remote_event(&b);
    EXPECT(!ft_remote_held());
    run(200);
    read_log();
    EXPECT(g_nprocs == 2);
    const struct proc *x = !strcmp(g_procs[0].app, "display:X") ? &g_procs[0] : &g_procs[1];
    const struct proc *y = x == &g_procs[0] ? &g_procs[1] : &g_procs[0];
    EXPECT(!strcmp(x->said, "mpr") && !strcmp(y->said, ""));
    return true;
}

// A ring buffer taken off the panel while an ordered message waits goes back once the
// socket has room, after it (a KWin window's stream had three, and its picture stopped).
static bool owed_buffers(void) {
    start(101, "192.0.2.7", "ring", 60);
    run(100);
    struct ft_event e = {.type = FT_MOTION, .screen = 100, .x = 5, .y = 5};
    for (int i = 0; i < 20000; ++i) ft_remote_event(&e);   // (the socket fills)
    ft_remote_key(100, 30, true);                          // waits
    run(1500);                                             // its three pictures: 0 and 1 come off the panel
    read_log();
    EXPECT(g_nprocs == 1 && !strcmp(g_procs[0].wire, "d30 R0 R1 "));
    return true;
}

// Every click on the panel typing has says "focus" again, and its blur keeps one place in the queue however
// many come: each used to keep another, and after a queue's worth of clicks (64; 8 here) every key's press
// there went nowhere until typing left.
static bool refocus(void) {
    start(101, "192.0.2.7", "stall", 60);
    run(100);
    for (int i = 0; i < 100; ++i) ft_remote_focus(100);
    ft_remote_key(100, 30, true);
    ft_remote_key(100, 30, false);
    run(1200);
    read_log();
    EXPECT(g_nprocs == 1 && !strcmp(g_procs[0].wire, "d30 u30 "));
    return true;
}

// A lone Alt's release goes with its F24 guard before it (F24 down, F24 up, Alt up) once its press went, the
// queue nearly full: its press keeps the places the guard takes. The guard's press used to find no room
// while Alt's release went in its own place, and the host opened its menu bar on the bare Alt.
static bool guarded_alt(void) {
    start(101, "192.0.2.7", "stall", 60);
    run(100);
    struct ft_event e = {.type = FT_MOTION, .screen = 100, .x = 5, .y = 5};
    for (int i = 0; i < 20000; ++i) ft_remote_event(&e);              // (the socket fills)
    ft_remote_touch_key(100, KEY_LEFTALT, true);                       // waits
    for (uint32_t k = 30; k < 36; ++k) ft_remote_key(100, k, true);    // the queue fills: one waits
    ft_remote_touch_key(100, KEY_F24, true);                           // the lone Alt's guard...
    ft_remote_touch_key(100, KEY_F24, false);
    ft_remote_touch_key(100, KEY_LEFTALT, false);                      // ...and its release
    for (uint32_t k = 36; k-- > 30;) ft_remote_key(100, k, false);
    run(1200);
    read_log();
    EXPECT(g_nprocs == 1 && !strcmp(g_procs[0].wire, "d56 d30 d194 u194 u56 u30 "));
    return true;
}

// The same for someone of a Together room's touch Alt on a window of the wearer's PC: the F24 ft-screens makes
// for their lone Alt (peerinput.h) takes the places their Alt's press kept, so the host gets F24 down, F24 up,
// Alt up however full the queue (their F24 found no room, and the host had a bare Alt).
static bool guarded_peer_alt(void) {
    start(101, "192.0.2.7", "stall", 60);
    run(100);
    struct ft_event e = {.type = FT_MOTION, .screen = 100, .x = 5, .y = 5};
    for (int i = 0; i < 20000; ++i) ft_remote_event(&e);              // (the socket fills)
    EXPECT(ft_remote_peer_key(100, KEY_LEFTALT, true));                // waits
    for (uint32_t k = 30; k < 36; ++k) ft_remote_key(100, k, true);    // the queue fills: one waits
    EXPECT(ft_remote_peer_key(100, KEY_F24, true) && ft_remote_peer_key(100, KEY_F24, false) &&
           ft_remote_peer_key(100, KEY_LEFTALT, false));               // the lone Alt's guard, and its release
    for (uint32_t k = 36; k-- > 30;) ft_remote_key(100, k, false);
    run(1200);
    read_log();
    EXPECT(g_nprocs == 1 && !strcmp(g_procs[0].wire, "D56 d30 D194 U194 U56 u30 "));
    return true;
}

// What the host took, as compositor.c needs it: a scroll or a button its socket dropped says no host took it
// (-1), so it doesn't count as input between a touch's lone Alt and its release (the host got a bare Alt tap);
// a touch modifier's press with no room left is turned away (false), quietly, and taken once there's room (the
// touch held it all the same, and the host never had it).
static bool what_took(void) {
    start(101, "192.0.2.7", "stall", 60);
    run(100);
    struct ft_event sc = {.type = FT_SCROLL, .screen = 100, .x = 5, .y = 5, .dy = 1};
    EXPECT(ft_remote_event(&sc) == 100);                               // (room: it went)
    struct ft_event b = {.type = FT_BUTTON, .screen = 100, .x = 5, .y = 5, .button = BTN_LEFT, .pressed = true};
    EXPECT(ft_remote_event(&b) == 100);                                // (and a click)
    b.pressed = false;
    EXPECT(ft_remote_event(&b) == 100);
    struct ft_event e = {.type = FT_MOTION, .screen = 100, .x = 5, .y = 5};
    for (int i = 0; i < 20000; ++i) EXPECT(ft_remote_event(&e) == -1);   // (the socket fills)
    EXPECT(ft_remote_event(&sc) == -1);                                // dropped: no host took it
    for (uint32_t k = 30; k < 33; ++k) EXPECT(ft_remote_key(100, k, true));   // three wait, keeping seven places
    EXPECT(!ft_remote_touch_key(100, KEY_LEFTALT, true));              // Alt keeps three more: no room
    b.pressed = true;
    EXPECT(ft_remote_event(&b) == -1);                                 // its move takes the last place: dropped
    EXPECT(!ft_remote_key(100, 33, true));                             // none now
    b.pressed = false;
    EXPECT(ft_remote_event(&b) == -1);                                 // (its press went nowhere: nor this)
    for (uint32_t k = 33; k-- > 30;) EXPECT(ft_remote_key(100, k, false));
    EXPECT(!ft_remote_touch_key(100, KEY_LEFTALT, false));             // (its press went nowhere: nor this)
    run(1200);                                                         // the queue goes: room again
    EXPECT(ft_remote_touch_key(100, KEY_LEFTALT, true) && ft_remote_touch_key(100, KEY_LEFTALT, false));
    run(300);
    read_log();
    EXPECT(g_nprocs == 1 && !strcmp(g_procs[0].wire, "d30 d31 d32 u32 u31 u30 d56 u56 "));
    return true;
}

// A window closed on the host: its panel goes instead of trying again. A full host is worth
// the usual retry.
static bool window_closed(void) {
    start(101, "192.0.2.7", "window:0x1", 60);
    start(102, "192.0.2.8", "window:0x2", 60);
    run(2600);
    read_log();
    int gone = 0, full = 0;
    for (int i = 0; i < g_nprocs; ++i) gone += !strcmp(g_procs[i].app, "window:0x1"), full += !strcmp(g_procs[i].app, "window:0x2");
    EXPECT(gone == 1 && !ft_remote_is(100) && g_destroyed == 1);
    EXPECT(full == 2 && ft_remote_is(101));
    char reply[256] = "";
    EXPECT(ft_remote_command("remotes", reply, sizeof reply) && !strncmp(reply, "ok 1 102:", 9));
    return true;
}

// A panel of a Together room: ft-peerpanel is told its panel, and the room's socket when that
// isn't the usual one. It waits for an old program of its own screen, and for nothing else:
// not another room panel's, not a host's queue.
static bool room_panels(void) {
    char reply[256] = "";
    cmd("remote 116 peer 9 1280x720 1.5 Screen 2");
    start(101, "192.0.2.7", "hang", 60);
    run(300);
    EXPECT(ft_remote_is(115) && ft_remote_command("remotes", reply, sizeof reply) &&
           !strcmp(reply, "ok 2 116:peer-9:live:1280x720 101:frame:live:1920x1080"));
    cmd("remote 116 peer 9 1280x720 1.5 Screen 2");   // the same again: nothing starts over
    cmd("remote 101 stop");                           // it hangs on its way out, for FT_REMOTE_QUIT_MS
    cmd("remote 116 stop");
    setenv("FT_TOGETHER_SOCKET", "ft_together_test", 1);
    cmd("remote 115 peer 10 1920x804 2.0");
    cmd("remote 116 peer 9 1920x1080 1.5 Screen 2");
    run(1200);
    read_log();
    EXPECT(g_nprocs == 4);
    const struct proc *first = NULL, *other = NULL, *again = NULL;
    for (int i = 0; i < g_nprocs; ++i) {
        const struct proc *q = &g_procs[i];
        if (!strcmp(q->app, "peer:9") && !strcmp(q->host, "room")) first = q;
        if (!strcmp(q->app, "peer:10") && !strcmp(q->host, "ft_together_test")) other = q;
        if (!strcmp(q->app, "peer:9") && !strcmp(q->host, "ft_together_test")) again = q;
    }
    EXPECT(first && other && again);
    EXPECT(first->term && first->gone && !first->killed);
    EXPECT(other->start < first->gone);    // another panel doesn't wait for it
    EXPECT(again->start >= first->gone);   // its own screen's next program does
    EXPECT(ft_remote_command("remotes", reply, sizeof reply) && !strcmp(reply, "ok 2 115:peer-10:live:1920x804 116:peer-9:live:1920x1080"));
    return true;
}

// What isn't a room's panel is refused, and an app can't be said to be one.
static bool room_panel_refused(void) {
    const char *bad[] = {"remote 116 peer x 1280x720 1.5", "remote 116 peer 9 1280x720", "remote 116 peer -1 1280x720 1.5",
                         "remote 116 peer 256 1280x720 1.5", "remote 116 peer 9 32x720 1.5", "remote 116 peer 9 1280x720 0.01",
                         "remote 117 peer 9 1280x720 1.5", "remote 116 start frame 192.0.2.7 peer:9 1920x1080 60 0 1.0"};
    for (size_t i = 0; i < sizeof bad / sizeof *bad; ++i) {
        char reply[256] = "";
        EXPECT(ft_remote_command(bad[i], reply, sizeof reply) && !strncmp(reply, "error", 5));
    }
    run(200);
    read_log();
    EXPECT(g_nprocs == 0 && !ft_remote_is(115));
    return true;
}

// The pointer leaving a room's panel is told to its program, once: by the leave itself, by the
// pointer turning up on another remote screen, and by its turning up on a screen of the
// desktop's. A remote display's stream is told of no leave.
static bool pointer_leaves(void) {
    cmd("remote 116 peer 9 1280x720 1.5");
    cmd("remote 115 peer 10 1280x720 1.5");
    start(101, "192.0.2.7", "display:X", 60);
    run(300);
    struct ft_event e = {.type = FT_MOTION, .screen = 115, .x = 5, .y = 5};
    ft_remote_event(&e);  // onto panel 9
    e.type = FT_LEAVE;
    ft_remote_event(&e);  // and off it
    ft_remote_event(&e);  // (said twice: told once)
    e.type = FT_MOTION;
    ft_remote_event(&e);  // onto it again
    e.screen = 114;
    ft_remote_event(&e);  // onto panel 10: 9 hears it left
    e.type = FT_LEAVE, e.screen = 115;
    ft_remote_event(&e);  // a late leave from 9: nothing, the pointer is on 10
    e.type = FT_MOTION, e.screen = 114;
    ft_remote_event(&e);  // ...where it still is
    e.type = FT_SCROLL, e.screen = 100, e.dy = 1;
    ft_remote_event(&e);  // onto the remote display: 10 hears it left
    e.type = FT_LEAVE;
    ft_remote_event(&e);  // off the remote display: its stream isn't told
    e.type = FT_MOTION, e.screen = 114;
    ft_remote_event(&e);  // back onto panel 10
    e.type = FT_BUTTON, e.screen = 115, e.button = 0x110, e.pressed = true;
    ft_remote_event(&e);  // a click on 9 (a move, then the button): 10 hears it left
    ft_remote_pointer_away();  // onto a screen of the desktop's
    ft_remote_pointer_away();
    run(300);
    read_log();
    EXPECT(g_nprocs == 3);
    const struct proc *nine = NULL, *ten = NULL, *display = NULL;
    for (int i = 0; i < g_nprocs; ++i) {
        const struct proc *q = &g_procs[i];
        if (!strcmp(q->app, "peer:9")) nine = q;
        if (!strcmp(q->app, "peer:10")) ten = q;
        if (!strcmp(q->app, "display:X")) display = q;
    }
    EXPECT(nine && ten && display);
    EXPECT(!strcmp(nine->said, "mlmlmpl"));
    EXPECT(!strcmp(ten->said, "mmlml"));
    EXPECT(!strcmp(display->said, "s"));
    return true;
}

// Someone else of a Together room on a window of the wearer's PC (peerinput.h): their pointer
// and keys go to its stream, a key in a word of its own, and only to a display whose stream
// runs: not to a room's panel or a number that is none. Where the wearer's pointer is and what
// the wearer holds stay as they were.
static bool someone_else(void) {
    start(101, "192.0.2.7", "display:X", 60);
    cmd("remote 116 peer 9 1280x720 1.5");
    run(300);
    int w = 0, h = 0;
    EXPECT(ft_remote_peer_size(100, &w, &h) && w == 1920 && h == 1080);
    EXPECT(!ft_remote_peer_size(115, &w, &h) && !ft_remote_peer_size(101, &w, &h) && !ft_remote_peer_size(0, &w, &h));
    struct ft_event e = {.type = FT_MOTION, .screen = 115, .x = 5, .y = 5};
    ft_remote_event(&e);  // the wearer's pointer is on the room's panel
    EXPECT(!ft_remote_held());
    struct ft_event theirs = {.type = FT_MOTION, .screen = 100, .x = 9, .y = 9};
    ft_remote_peer_event(&theirs);
    theirs.type = FT_BUTTON, theirs.button = 0x110, theirs.pressed = true;
    ft_remote_peer_event(&theirs);  // (a move first: the host's pointer may have been elsewhere)
    EXPECT(!ft_remote_held());      // theirs isn't the wearer's
    e.type = FT_BUTTON, e.screen = 100, e.button = 0x110, e.pressed = true;
    ft_remote_event(&e);  // the wearer presses there: the room's panel hears the pointer left
    theirs.pressed = false;
    ft_remote_peer_event(&theirs);
    EXPECT(ft_remote_held());  // ...and the wearer's isn't theirs
    theirs.type = FT_SCROLL, theirs.dy = 1;
    ft_remote_peer_event(&theirs);
    ft_remote_peer_key(100, 30, true), ft_remote_peer_key(100, 30, false);
    ft_remote_key(100, 30, true);
    theirs.screen = 115, ft_remote_peer_event(&theirs), ft_remote_peer_key(115, 30, true);  // a room's panel
    theirs.screen = 7, ft_remote_peer_event(&theirs), ft_remote_peer_key(7, 30, true);      // no remote screen
    e.pressed = false;
    ft_remote_event(&e);
    EXPECT(!ft_remote_held());
    start(102, "192.0.2.8", "display:Y", 60);
    EXPECT(!ft_remote_peer_size(101, &w, &h));  // its stream hasn't started yet
    run(300);
    EXPECT(ft_remote_peer_size(101, &w, &h));
    read_log();
    const struct proc *nine = NULL, *display = NULL;
    for (int i = 0; i < g_nprocs; ++i) {
        if (!strcmp(g_procs[i].app, "peer:9")) nine = &g_procs[i];
        if (!strcmp(g_procs[i].app, "display:X")) display = &g_procs[i];
    }
    EXPECT(nine && display);
    EXPECT(!strcmp(display->said, "mmpmpmrsKKkmr"));
    EXPECT(!strcmp(nine->said, "ml"));
    return true;
}

// A window panel's stream that ended: tried again after 0.2 s, not 2 s (the host's 404 then
// takes the panel). A display's waits the usual 2 s.
static bool window_retry(void) {
    start(101, "192.0.2.7", "window:0x3", 60);
    run(900);
    read_log();
    EXPECT(g_nprocs >= 2 && g_procs[1].start - g_procs[0].gone < 600);
    return true;
}

// Apple High Performance Screen Sharing apps ("apple:virtual@2") accept '@' and run ft-appless
// ($FT_APPLESS), following the same one-stream-per-display and host_busy rules.
static bool apple_backend(void) {
    start(101, "192.0.2.7", "apple:virtual@2", 60);
    run(300);
    cmd("remote 101 stop");
    start(101, "192.0.2.7", "apple:physical", 60);
    run(1200);
    read_log();
    EXPECT(g_nprocs == 2);
    EXPECT(!strcmp(g_procs[0].app, "apple:virtual@2") && !strcmp(g_procs[1].app, "apple:physical"));
    EXPECT(g_procs[1].start >= g_procs[0].gone);
    char reply[256];
    EXPECT(ft_remote_command("remote 101 start frame 192.0.2.7 monitor@2 1920x1080 60 0 1.0 test", reply, sizeof reply));
    EXPECT(!strcmp(reply, "error client, host or app has other characters"));  // '@' is only a Mac's
    // The headset off: no display's stream starts, a room's panel does.
    cmd("remote 101 stop");
    ft_remote_away(true);
    EXPECT(ft_remote_command("remote 101 start frame 192.0.2.7 Desktop 1920x1080 60 0 1.0 test", reply, sizeof reply));
    EXPECT(!strcmp(reply, "error the headset is off: it starts when the headset is back on"));
    EXPECT(ft_remote_command("remote 116 peer 9 1920x1080 1.0 room", reply, sizeof reply) && !strncmp(reply, "ok", 2));
    cmd("remote 116 stop");
    ft_remote_away(false);
    EXPECT(ft_remote_command("remote 101 start frame 192.0.2.7 Desktop 1920x1080 60 0 1.0 test", reply, sizeof reply));
    EXPECT(!strncmp(reply, "ok", 2));
    // A PC app window's scale, for its menu: the panel's only, 0 to 4.
    cmd("remote 101 scale 1.25");
    EXPECT(!strcmp(g_scaled, "100 1.25 0x0"));
    cmd("remote 101 scale 1.25 1340x910");
    EXPECT(!strcmp(g_scaled, "100 1.25 1340x910"));
    cmd("remote 101 scale 1.25 1340x910 answer");
    EXPECT(!strcmp(g_scaled, "100 1.25 1340x910!"));
    cmd("remote 101 scale 1.5 answer");
    EXPECT(!strcmp(g_scaled, "100 1.5 0x0!"));
    cmd("remote 101 scale 0");
    EXPECT(!strcmp(g_scaled, "100 0 0x0"));
    const char *bad[] = {"remote 101 scale", "remote 101 scale x", "remote 101 scale 5", "remote 101 scale -1",
                         "remote 101 scale 1 2", "remote 101 scale nan", "remote 101 scale 1 10x", "remote 101 scale 1 10x10x",
                         "remote 101 scale 1 -1x5", "remote 101 scale 1 10x10 answers", "remote 101 scale answer", "remote 102 scale 1"};
    for (size_t i = 0; i < sizeof bad / sizeof *bad; ++i)
        EXPECT(ft_remote_command(bad[i], reply, sizeof reply) && !strncmp(reply, "error", 5));
    EXPECT(!strcmp(g_scaled, "100 0 0x0"));
    cmd("remote 101 stop");
    return true;
}

// A panel that goes (`remote N stop`: the headset off, disconnected, put away) tells its ft-stream so ("quit
// end": a PC monitor's stream then tells its host it ended on purpose, #15); one that starts over (new
// settings, or `remote N stop again`: a host's or a route's) says only "quit".
static bool end_or_again(void) {
    start(101, "192.0.2.7", "display:X", 60);
    run(300);
    start(101, "192.0.2.7", "display:X", 30);   // new settings
    run(1200);
    cmd("remote 101 stop again");
    start(101, "192.0.2.7", "display:X", 60);
    run(1200);
    cmd("remote 101 stop");
    run(1200);
    read_log();
    EXPECT(g_nprocs == 3);
    EXPECT(g_procs[0].quit == 'q');
    EXPECT(g_procs[1].quit == 'q');
    EXPECT(g_procs[2].quit == 'Q');
    return true;
}

int main(int argc, char **argv) {
    if (argc > 8 && !strcmp(argv[1], "stream")) {
        snprintf(g_log, sizeof g_log, "%s/events.log", getenv("XDG_RUNTIME_DIR"));
        return fake_stream(argv[2], argv[8]);
    }
    if (argc > 4 && !strcmp(argv[1], "--panel") && !strcmp(argv[3], "--fd") && !strcmp(argv[4], "3")) {
        char app[64];
        snprintf(app, sizeof app, "peer:%s", argv[2]);
        snprintf(g_log, sizeof g_log, "%s/events.log", getenv("XDG_RUNTIME_DIR"));
        return fake_stream(argc == 7 && !strcmp(argv[5], "--socket") ? argv[6] : argc == 5 ? "room" : "odd", app);
    }
    char dir[] = "/tmp/remote-test-XXXXXX", self[PATH_MAX];
    if (!mkdtemp(dir)) return perror("mkdtemp"), 2;
    const ssize_t n = readlink("/proc/self/exe", self, sizeof self - 1);
    if (n <= 0) return perror("readlink"), 2;
    self[n] = 0;
    setenv("FT_STREAM", self, 1);
    setenv("FT_APPLESS", self, 1);
    setenv("FT_PEERPANEL", self, 1);
    unsetenv("FT_TOGETHER_SOCKET");
    setenv("XDG_RUNTIME_DIR", dir, 1);  // ft-stream's logs
    snprintf(g_log, sizeof g_log, "%s/events.log", dir);
    const struct { const char *name; scenario s; } all[] = {
        {"stop then start", stop_start}, {"new settings", new_settings}, {"same host", same_host},
        {"other host", other_host},      {"hung ft-stream", hung},       {"focus and blur", focus_blur},
        {"window closed", window_closed}, {"window retry", window_retry}, {"room panels", room_panels},
        {"room panel refused", room_panel_refused}, {"pointer leaves", pointer_leaves}, {"someone else", someone_else},
        {"named for its tile", named}, {"live", live},
        {"apple backend", apple_backend},   {"touch keys and resets", touch_keys_and_resets},
        {"input before live", input_before_live}, {"full socket", full_socket},
        {"release where pressed", release_where_pressed}, {"owed buffers", owed_buffers},
        {"refocus", refocus}, {"guarded alt", guarded_alt}, {"guarded peer alt", guarded_peer_alt}, {"what took", what_took},
        {"a PC monitor going live", monitor_live}, {"its end or starting over", end_or_again},
    };
    int failed = 0;
    for (size_t i = 0; i < sizeof all / sizeof *all; ++i) {
        unlink(g_log);
        failed += !check(all[i].name, all[i].s);
    }
    char rm[PATH_MAX + 16];
    snprintf(rm, sizeof rm, "rm -rf %s", dir);
    if (system(rm)) {}
    return failed ? 1 : 0;
}
