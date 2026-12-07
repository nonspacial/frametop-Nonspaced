// Remote screens (remote.c): displays of other machines, streamed by ft-stream
// (stream/ft-stream.cpp) and shown as panels of their own, with every screen's controls.
#pragma once

#include <stdbool.h>
#include <stdint.h>
#include <sys/types.h>

#include <wayland-server-core.h>

#include "vr.h"

// Remote screens are numbered from here (from 1, like the others), clear of KWin's screens
// and spare outputs, so their numbers don't move when the desktop's screens change.
#define FT_REMOTE_FIRST 101
#define FT_REMOTE_MAX 16

// vr: connected to SteamVR (without it, no stream starts: there'd be no panel).
void ft_remote_init(struct wl_event_loop *loop, bool vr);
void ft_remote_shutdown(void);
// Whether screen `index` (from 0) is a remote screen that's running.
bool ft_remote_is(int index);
// Pointer input on a remote screen's panel. For a button or a scroll, the remote screen whose host took
// it (a button's release goes where its press went), -1 if none did (a full queue, a stream not taking
// input yet) or for anything else.
int ft_remote_event(const struct ft_event *e);
// The pointer is on a screen that isn't a remote one: a room's panel it was on is told it left.
void ft_remote_pointer_away(void);
// A key (linux KEY_* code) for remote screen `index`: true if its host takes it (it goes, or waits its
// turn in the socket); a press is turned away while it doesn't take input yet or with no room left, and a
// release whose press went nowhere goes nowhere too.
bool ft_remote_key(int index, uint32_t code, bool pressed);
// A touch modifier's key, or its lone Alt's F24 guard (screens/touchmods.h), for remote screen `index`:
// "key CODE 1|0 touch". Not typing: the touch follows the right laser, wherever typing goes, so ft-stream
// sends it without sending the desktop's clipboard to that host as a typed key's press does. True as
// ft_remote_key's.
bool ft_remote_touch_key(int index, uint32_t code, bool pressed);
// Typing went to remote screen `index` (a click or a spin to it): the shared clipboard sends the
// desktop's text to its host (stream/clipboard.h). Said on every click; ft-stream acts once.
void ft_remote_focus(int index);
// Typing went elsewhere: the keys it holds on the host come up (and gamepad mode's pad goes),
// and the shared clipboard brings the host's text back. Not the n keys in keep ("blur keep 42 56",
// which every backend but a Mac's knows: screens/touchmods.h's ft_touch_blur decides): touch modifiers
// the right laser still holds there, which come up their own way.
void ft_remote_blur(int index, const uint32_t *keep, unsigned n);
// Gamepad mode's pad state for remote screen `index`: "pad B LT RT LX LY RX RY" or "pad off"
// (from the input relay, input/vrpad.py).
void ft_remote_pad(int index, const char *msg);
// Input from someone else of a Together room (peerinput.h), on a window of the wearer's PC that
// they were given. It goes through the display's own stream, apart from the wearer's: nothing
// here moves where the wearer's pointer is said to be, or lets go of what the wearer pressed.
//
// The size in pixels of remote screen `index`, when it is another machine's display whose
// stream runs. False for anything else, a room's panel too.
bool ft_remote_peer_size(int index, int *width, int *height);
// Their motion, button (where it says, as the host's pointer may have been elsewhere since) or scroll.
void ft_remote_peer_event(const struct ft_event *e);
// Their key. It doesn't say that typing came to the display, as the wearer's key does: the
// shared clipboard sends the desktop's text to a host only for the wearer. F24 is a touch Alt's guard
// (screens/peerinput.h makes it for their touch's lone Alt): marked so, it reaches a Moonlight host as
// a touch's guard does. True if the host took it (compositor.c's peer_key holds it there then: touchmods.h's
// ft_touch_peer_send).
bool ft_remote_peer_key(int index, uint32_t code, bool pressed);
// Whether the wearer holds a mouse button that went down on a remote screen.
bool ft_remote_held(void);
// Every tick: each stream hears how much of its screen you see, and lost ones restart.
void ft_remote_tick(void);
// A child process exited: true if it was one of ours.
bool ft_remote_child(pid_t pid, int status);
// "remote ..." and "remotes" commands; false for anything else.
bool ft_remote_command(const char *cmd, char *reply, int size);

// compositor.c's: remote screen `index`'s stream ended (its panel may go, and another display take its
// index), or a new one there takes input (ft-stream's "input", or "state live" from a program that doesn't
// say it; nothing was sent there before): nothing ft-screens sent is down on its host now (touchmods.h's
// ft_touch_target_reset). Input waits for that: until then, key and pointer input there goes nowhere.
void ft_screens_remote_reset(int index);
