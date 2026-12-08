// Which ft_vr_command (vrcommand.cpp) a "@ft_screens" command is, and its arguments: the
// command chain's conditions, in its order, on one Cmd. The order matters (the first
// match wins: "curve 1 on" before "curve 1 1.5", "spindistance" before "spin ", a
// "steamvrmode" with too few numbers is no "steamvr " list), and so do the partial
// scans a failed condition leaves behind, which later branches can read: they land
// in the same Cmd fields as before. Header only, no OpenVR, so its test runs anywhere
// (screens/tests/vrcmd-test.cpp). The commands are listed above ft_vr_command.
#pragma once

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>

#include "centrepanel.h"   // (kKeep)
#include "posemath.h"      // (kTiltMaxDeg)

namespace vrcmd {

enum Verb {
    Unknown,
    Place, Width, CurveOnOff, Curve, Pin, Unpin, Get, Screens, Universe, Head, Reach,
    Visibility, Wrist, Gesture, GamepadPill, Concealed, ConcealReveal, HideShowToggle,
    Pause, InGames, SteamvrMode, Controllers, PadMode, HandSetting, SpinDistance, Hands,
    SteamvrList, Typing, CalPanel, Ray, Turn, HandInput, PalmMenu, GrabThat, Cutouts, Wallpaper,
    Float, Hold, Unfloat, Pose, Sub, Minimized, Moving, Torn, CarryToggle, CarryTake, CarryTurn, Carry, Up,
    WindowDrag, Pulled,
    Spin, Shift, ShiftBack, Recentre, ArrangedFrom,
    Anchor, Stay, Tile, Tiles, FloatApp, BarSide, CurveSet, SizeLock, Join, Joins, KdeSpotSet, Tilt, Centre, Park,
    Front, Debug, State,  // keep State last: kLastVerb, and the test walks Place..kLastVerb
};
constexpr Verb kLastVerb = State;

// Every argument any branch scans, named as in ft_vr_command.
struct Cmd {
    int n = 0;                            // the screen; centre: the PC's centre panel (0: none, Screen 1; kKeep)
    int to = 0;                           // join: the panel it's joined to (-1: none)
    double x = 0, y = 0, z = 0, yaw = 0, pitch = 0, roll = 0, w = 0;
    char word[16] = {}, hand[16] = {};
    float r[12] = {};
    int got = 0;                          // pin: how many it scanned (2, or 14 with a pose); arrangedfrom: 4 told, 0 asked
    unsigned pad = 0, app = 0, mine = 0, steamTheater = 0, gameTheater = 0;  // steamvrmode (mine: read by nobody now; the fourth and fifth: optional, 0)
    char key[48] = {};                    // handsetting
    double m = 0;                         // spindistance
    char sl[16] = {}, sr[16] = {};        // hands
    int tl = 0, tr = 0;                   // typing
    int calOn = 0;                        // calpanel
    int rl = 0, rr = 0;                   // ray
    int x0 = 0, y0 = 0, w0 = 0, h0 = 0, t0 = 0;  // float (sub reuses x0..h0)
    int ms = 0;                           // hold
    int k0 = 0;                           // sub
    int on = 0;                           // minimized
    int seq = 0;                          // pulled; kdespot: its question's generation (-1: none)
    int gx = 0, gy = 0;                   // torn
    char mod[16] = {}, b1[16] = {}, b2[16] = {}, b3[16] = {};  // windowdrag
    double da = 0, db = 0;                // carryturn
    char appId[128] = {};                 // floatapp: the window's app (ft-floatd's desktop file name); `on`: "asked"
    char host[64] = {};                   // centre: the PC (ft-layout's key for it)
    bool slide = false;                   // conceal, reveal: "slide", a user's own hide or show: joined rows slide (#23)
    const char *rest = nullptr;           // tiles: "clear", "gaps", "pack", "recentre" or "set ..." (what follows "tiles ");
                                          // centre: the PC's display panels (screen numbers, after the centre's)
};

// Which of ft_vr_command's handlers (vrcommand.cpp's, or one beside its state) runs a verb: one per
// group of commands. A verb's case must be in the handler of the group named here, or it answers
// "error unknown command".
enum Group { NoGroup, PanelGroup, ReadoutGroup, VisibilityGroup, HelperWordGroup, HandFeatureGroup, CutoutsGroup, FloatGroup, SpinGroup,
             TileGroup };

inline Group GroupOf(Verb v) {
    switch (v) {
    case Place: case Width: case CurveOnOff: case Curve: case Pin: case Unpin: case Get: case Pose: case Front: case BarSide: case CurveSet: case SizeLock:
    case Join: case Joins: case KdeSpotSet: case Tilt: case Centre: case Park:
        return PanelGroup;
    case Screens: case Universe: case Head: case Reach: case GamepadPill: case Concealed: case Debug: case State:
        return ReadoutGroup;
    case Visibility: case Wrist: case Gesture: case ConcealReveal: case HideShowToggle: case Pause: case InGames:
    case SteamvrMode: case Controllers: case PadMode:
        return VisibilityGroup;
    case HandSetting: case SpinDistance: case Hands: case SteamvrList: case Typing: case CalPanel: case Ray: case Turn:
        return HelperWordGroup;
    case HandInput: case PalmMenu: case GrabThat:
        return HandFeatureGroup;
    case Cutouts: case Wallpaper:
        return CutoutsGroup;
    case Float: case Hold: case Unfloat: case Sub: case Minimized: case Moving: case Torn: case CarryToggle:
    case CarryTake: case CarryTurn: case Carry: case Up: case WindowDrag: case Pulled:
        return FloatGroup;
    case Spin: case Shift: case ShiftBack: case Recentre: case ArrangedFrom:
        return SpinGroup;
    case Anchor: case Stay: case Tile: case Tiles: case FloatApp:
        return TileGroup;
    case Unknown:
        break;
    }
    return NoGroup;
}

constexpr long kMaxScreen = 100000;   // an overflow guard: ft-screens numbers its panels far below this (remote displays from 101)

// One or more screen numbers (1 to kMaxScreen; none too, with `none`), separated by spaces, and nothing else.
inline bool ScreenNumbers(const char *s, bool none = false) {
    int count = 0;
    while (*s) {
        while (*s == ' ') ++s;
        if (!*s) break;
        if (*s < '1' || *s > '9') return false;
        char *end = nullptr;
        if (std::strtol(s, &end, 10) > kMaxScreen || (*end && *end != ' ')) return false;
        s = end, ++count;
    }
    return count > 0 || none;
}

inline Verb Parse(const char *cmd, Cmd &c) {
    float *r = c.r;
    // "park N X Y Z YAW PITCH ROLL METRES HEIGHT CURVE": a PC monitor's panel hidden with its monitor put
    // away has no stream and so no panel: its place kept (as `place` takes it), a ghost its row closes over
    // until it's shown (#23); w the width, da the height, db the curve; word "keep": a place it has already
    // stays (a display connected again, the headset back on: Sol, #23 round 2)
    if (char more; !std::strncmp(cmd, "park ", 5)) {
        c.word[0] = 0;
        const int got = std::sscanf(cmd, "park %d %lf %lf %lf %lf %lf %lf %lf %lf %lf %15s %c", &c.n, &c.x, &c.y, &c.z, &c.yaw, &c.pitch,
                                    &c.roll, &c.w, &c.da, &c.db, c.word, &more);
        if (got == 10 || (got == 11 && !std::strcmp(c.word, "keep"))) return Park;
        c.word[0] = 0;
    }
    if (std::sscanf(cmd, "place %d %lf %lf %lf %lf %lf %lf", &c.n, &c.x, &c.y, &c.z, &c.yaw, &c.pitch, &c.roll) == 7)
        return Place;
    if (std::sscanf(cmd, "width %d %lf", &c.n, &c.w) == 2) return Width;
    if (std::sscanf(cmd, "curve %d %7s", &c.n, c.word) == 2 && (!std::strcmp(c.word, "on") || !std::strcmp(c.word, "off")))
        return CurveOnOff;
    if (std::sscanf(cmd, "curveset %d %lf", &c.n, &c.w) == 2) return CurveSet;
    if (std::sscanf(cmd, "sizelock %d %7s", &c.n, c.word) == 2 && (!std::strcmp(c.word, "on") || !std::strcmp(c.word, "off")))
        return SizeLock;
    if (std::sscanf(cmd, "curve %d %lf", &c.n, &c.w) == 2) return Curve;
    c.got = std::sscanf(cmd, "pin %15s %15s %f %f %f %f %f %f %f %f %f %f %f %f", c.word, c.hand, &r[0], &r[1], &r[2],
                        &r[3], &r[4], &r[5], &r[6], &r[7], &r[8], &r[9], &r[10], &r[11]);
    if (c.got >= 2) return Pin;
    if (std::sscanf(cmd, "unpin %15s", c.word) == 1) return Unpin;
    if (std::sscanf(cmd, "get %d", &c.n) == 1) return Get;
    // "join N TO REL POINT": joined to panel TO (edgesnap.h's names); "join N none": not joined; "joins": every join
    if (std::sscanf(cmd, "join %d %d %15s %15s", &c.n, &c.to, c.word, c.hand) == 4) return Join;
    if (std::sscanf(cmd, "join %d %15s", &c.n, c.word) == 2 && !std::strcmp(c.word, "none")) return c.to = -1, Join;
    if (std::strcmp(cmd, "joins") == 0) return Joins;
    // "tilt N DEGREES": N's row tilted that far toward you (negative: away) about its hinge, as the bar
    // menu's Tilt would; "tilt N face": facing you again (tiltrow.h). `word` is "face" or empty.
    if (std::sscanf(cmd, "tilt %d %15s", &c.n, c.word) == 2 && !std::strcmp(c.word, "face")) return Tilt;
    if (char more; std::sscanf(cmd, "tilt %d %lf %c", &c.n, &c.pitch, &more) == 2 && std::fabs(c.pitch) <= posemath::kTiltMaxDeg)
        return c.word[0] = 0, Tilt;
    // "kdespot N TO REL POINT [gen G]" or "kdespot N none [gen G]": ft-layout kde-spot's answer (the KDE
    // layout's snap point) to the question of generation G (seq; -1 without one: no question's)
    if (!std::strncmp(cmd, "kdespot ", 8)) {
        c.seq = -1;
        int got = std::sscanf(cmd, "kdespot %d %d %15s %15s gen %d", &c.n, &c.to, c.word, c.hand, &c.seq);
        if (got >= 4) return KdeSpotSet;
        got = std::sscanf(cmd, "kdespot %d %15s gen %d", &c.n, c.word, &c.seq);
        if (got >= 2 && !std::strcmp(c.word, "none")) return c.to = -1, KdeSpotSet;
        c.seq = 0;
    }
    // "centre HOST C M...": PC HOST's display panels are M (all of them), going by its primary monitor's panel
    // C ("none": Screen 1; "keep": as it was, ft-layout couldn't ask the PC), as ft-layout tells it
    // (centrepanel.h). Screen numbers from 1; none at all only with keep (the PC has no display panels).
    if (!std::strncmp(cmd, "centre ", 7)) {
        int at = 0, end = 0;
        if (std::sscanf(cmd, "centre %63[A-Za-z0-9._:-]%n %15s %n", c.host, &end, c.word, &at) == 2 && cmd[end] == ' ' && at > 0) {
            char *last = nullptr;
            const long n = std::strtol(c.word, &last, 10);
            const bool keep = !std::strcmp(c.word, "keep");
            if (ScreenNumbers(cmd + at, keep)) {
                if (keep) return c.n = centrepanel::kKeep, c.rest = cmd + at, Centre;
                if (!std::strcmp(c.word, "none")) return c.n = 0, c.rest = cmd + at, Centre;
                if (last && !*last && n > 0 && n <= kMaxScreen) return c.n = int(n), c.rest = cmd + at, Centre;
            }
        }
        c.word[0] = c.host[0] = 0;
    }
    if (std::strncmp(cmd, "screens", 7) == 0) return Screens;
    if (std::strcmp(cmd, "universe") == 0) return Universe;
    // "recentre", or "recentre N DEGREES": the screen the rest go by, and where the layout has it round you
    if (std::strcmp(cmd, "recentre") == 0) return c.n = 0, c.yaw = 0, Recentre;
    if (char more; std::sscanf(cmd, "recentre %d %lf %c", &c.n, &c.yaw, &more) == 2 && c.n > 0 && std::fabs(c.yaw) <= 360) return Recentre;
    // "arrangedfrom": where the screens were last arranged from; with X Y Z DEGREES, told (vrarrangedfrom.cpp)
    if (std::strcmp(cmd, "arrangedfrom") == 0) return c.got = 0, ArrangedFrom;
    if (char more; !std::strncmp(cmd, "arrangedfrom ", 13) && std::sscanf(cmd + 13, "%lf %lf %lf %lf %c", &c.x, &c.y, &c.z, &c.yaw, &more) == 4)
        return c.got = 4, ArrangedFrom;
    if (std::strncmp(cmd, "head", 4) == 0) return Head;
    if (std::strcmp(cmd, "reach") == 0) return Reach;
    if (std::sscanf(cmd, "visibility %15s", c.word) == 1) return Visibility;
    if (std::sscanf(cmd, "wrist %lf", &c.w) == 1) return Wrist;
    if (std::sscanf(cmd, "gesture %15s %lf", c.hand, &c.w) == 2) return Gesture;
    if (std::strcmp(cmd, "gamepadpill") == 0) return GamepadPill;
    if (std::strncmp(cmd, "concealed", 9) == 0) return Concealed;
    // "conceal N|all [slide]", "reveal N|all [slide]": slide, the user's own (ft-layout hide, Frametop Settings), so
    // the joined rows close up or open out (#23); a profile's or desktopless mode's slides nothing
    if (!std::strncmp(cmd, "conceal ", 8) || !std::strncmp(cmd, "reveal ", 7)) {
        char extra[16] = {}, more = 0;
        const int got = std::sscanf(std::strchr(cmd, ' ') + 1, "%15s %15s %c", c.word, extra, &more);
        c.slide = got == 2 && !std::strcmp(extra, "slide");
        if (got == 1 || c.slide) return ConcealReveal;
    }
    if (!std::strncmp(cmd, "hide", 4) || !std::strncmp(cmd, "show", 4) || !std::strncmp(cmd, "toggle", 6))
        return HideShowToggle;
    if (std::sscanf(cmd, "pause %15s", c.word) == 1) return Pause;
    if (std::sscanf(cmd, "ingames %15s", c.word) == 1) return InGames;
    if (std::sscanf(cmd, "steamvrmode %u %u %u %u %u", &c.pad, &c.app, &c.mine, &c.steamTheater, &c.gameTheater) >= 3) return SteamvrMode;
    if (std::sscanf(cmd, "controllers %15s", c.word) == 1) return Controllers;
    // "padmode off [<why>]": the why is one word, or none
    if (!std::strcmp(cmd, "padmode off") || !std::strncmp(cmd, "padmode off ", 12)) {
        c.word[0] = 0;
        std::sscanf(cmd + 11, " %15s", c.word);
        return PadMode;
    }
    if (!std::strncmp(cmd, "handsetting ", 12) && std::sscanf(cmd, "handsetting %47s %15s", c.key, c.word) == 2)
        return HandSetting;
    if (std::sscanf(cmd, "spindistance %lf", &c.m) == 1) return SpinDistance;
    if (std::sscanf(cmd, "hands %15s %15s %d", c.sl, c.sr, &c.n) == 3) return Hands;
    if (!std::strncmp(cmd, "steamvr ", 8)) return SteamvrList;
    if (std::sscanf(cmd, "typing %d %d", &c.tl, &c.tr) == 2) return Typing;
    if (std::sscanf(cmd, "calpanel %d", &c.calOn) == 1) return CalPanel;
    if (std::sscanf(cmd, "ray %d %d", &c.rl, &c.rr) == 2) return Ray;
    if (!std::strncmp(cmd, "turn ", 5)) return c.rest = cmd + 5, Turn;   // the pointer helper's two-hand turn (vrturn.cpp)
    if (std::sscanf(cmd, "handinput %15s", c.word) == 1) return HandInput;
    if (std::sscanf(cmd, "palmmenu %15s", c.word) == 1) return PalmMenu;
    if (std::sscanf(cmd, "grabthat %15s", c.word) == 1) return GrabThat;
    if (std::sscanf(cmd, "cutouts %15s", c.word) == 1) return Cutouts;
    if (std::sscanf(cmd, "wallpaper %15s", c.word) == 1) return Wallpaper;
    if (std::sscanf(cmd, "float %d %lf %d %d %d %d %d", &c.n, &c.w, &c.x0, &c.y0, &c.w0, &c.h0, &c.t0) == 7) return Float;
    if (std::sscanf(cmd, "hold %d %d", &c.n, &c.ms) == 2) return Hold;
    if (std::sscanf(cmd, "unfloat %d", &c.n) == 1) return Unfloat;
    if (std::sscanf(cmd, "pose %d %f %f %f %f %f %f %f %f %f %f %f %f", &c.n, &r[0], &r[1], &r[2], &r[3], &r[4], &r[5],
                    &r[6], &r[7], &r[8], &r[9], &r[10], &r[11]) == 13)
        return Pose;
    if (std::sscanf(cmd, "sub %d %d %d %d %d %d", &c.n, &c.k0, &c.x0, &c.y0, &c.w0, &c.h0) == 6 ||
        (std::sscanf(cmd, "sub %d %d %15s", &c.n, &c.k0, c.word) == 3 && !std::strcmp(c.word, "off")))
        return Sub;
    if (std::sscanf(cmd, "minimized %d %d", &c.n, &c.on) == 2) return Minimized;
    if (!std::strncmp(cmd, "moving ", 7)) return Moving;
    if (std::sscanf(cmd, "torn %d %d %d", &c.n, &c.gx, &c.gy) == 3) return Torn;
    if (std::strcmp(cmd, "carry toggle") == 0) return CarryToggle;
    if (std::sscanf(cmd, "carry take %d", &c.n) == 1) return CarryTake;
    if (std::sscanf(cmd, "carryturn %lf %lf", &c.da, &c.db) == 2) return CarryTurn;
    if (std::sscanf(cmd, "carry %d", &c.n) == 1) return Carry;
    // "up", or "up lost": the pointer helper's release of a hand ray's press, lost when the hand or the ray
    // went (not a drop: a swap armed isn't made, vrpanelswap.cpp)
    if (std::strcmp(cmd, "up") == 0) return c.word[0] = 0, Up;
    if (std::strcmp(cmd, "up lost") == 0) return std::strcpy(c.word, "lost"), Up;
    if (std::sscanf(cmd, "windowdrag %15s %15s %15s %15s", c.mod, c.b1, c.b2, c.b3) == 4) return WindowDrag;
    if (std::sscanf(cmd, "pulled %d %lf %lf %d", &c.n, &c.x, &c.y, &c.seq) >= 3) return Pulled;   // (no SEQ: 0, refused)
    if (!std::strncmp(cmd, "spin ", 5)) return Spin;
    char more = 0;
    if (std::sscanf(cmd, "shift %lf %lf %lf %c", &c.x, &c.z, &c.yaw, &more) == 3) return Shift;
    if (std::strcmp(cmd, "shift back") == 0) return ShiftBack;
    // the dashboard tiles (vrtiles.cpp's TileCommand): "tiles" before "tile ", which would read its "s"
    if (std::sscanf(cmd, "anchor %15s %15s", c.word, c.hand) == 2) return Anchor;
    if (std::sscanf(cmd, "stay %15s %15s", c.word, c.hand) == 2) return Stay;
    if (std::strcmp(cmd, "tiles") == 0) return Tiles;
    if (!std::strcmp(cmd, "tiles clear") || !std::strcmp(cmd, "tiles gaps") || !std::strcmp(cmd, "tiles recentre") || !std::strcmp(cmd, "tiles pack") ||
        ((!std::strncmp(cmd, "tiles set", 9) || !std::strncmp(cmd, "tiles add", 9)) && (!cmd[9] || cmd[9] == ' ')) ||
        (!std::strncmp(cmd, "tiles centre", 12) && (!cmd[12] || cmd[12] == ' ')) || !std::strncmp(cmd, "tiles arc ", 10) ||
        (!std::strncmp(cmd, "tiles remember", 14) && (!cmd[14] || cmd[14] == ' ')))
        return c.rest = cmd + 6, Tiles;   // "clear", or "set N STATE; N STATE..." ("add": more of the same set);
                                          // "centre [N]", "arc N": the centre display; "remember [KEY STATE]": a profile's (vrtiles.cpp)
    if (std::sscanf(cmd, "tile %15s", c.word) == 1) return Tile;
    // "floatapp N APP [asked]": asked, the user floated it off the desktop just now (it stays in the room)
    if (const int got = std::sscanf(cmd, "floatapp %d %127s %15s", &c.n, c.appId, c.word); got >= 2)
        return c.on = got == 3 && !std::strcmp(c.word, "asked"), FloatApp;
    if (std::sscanf(cmd, "barside %d %15s", &c.n, c.word) == 2) return BarSide;
    if (std::sscanf(cmd, "front %d", &c.n) == 1) return Front;
    if (std::strcmp(cmd, "debug") == 0) return Debug;
    if (std::strncmp(cmd, "state", 5) == 0) return State;
    return Unknown;
}

// Whether a "shift" is one ft_vr_command makes: metres a panel's place still tells apart a
// millimetre at, degrees within a turn, and numbers at all.
constexpr double kShiftFurthest = 5000;
inline bool ShiftOk(const Cmd &c) { return std::fabs(c.x) <= kShiftFurthest && std::fabs(c.z) <= kShiftFurthest && std::fabs(c.yaw) <= 360; }
// Whether an "arrangedfrom" it is told is a head's place and yaw: numbers, in metres a room's coordinates
// reach (its own limit: a shift's is how far a step goes), and within a turn.
constexpr double kHeadFurthest = 5000;
inline bool ArrangedFromOk(const Cmd &c) {
    return std::fabs(c.x) <= kHeadFurthest && std::fabs(c.y) <= kHeadFurthest && std::fabs(c.z) <= kHeadFurthest && std::fabs(c.yaw) <= 360;
}

}  // namespace vrcmd
