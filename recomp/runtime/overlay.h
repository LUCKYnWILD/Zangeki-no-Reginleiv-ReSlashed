// What the port draws over the game's picture: its settings menu and the frame rate.
// The menu's state changes on the window's thread, from keys (window.c) and controllers
// (pads.c); the graphics thread copies what's drawn into the window (gx_vulkan_show.c).
#pragma once
#include <stdint.h>

enum { OVERLAY_MENU, OVERLAY_FPS, OVERLAYS };
enum { OVERLAY_MOST_PIXELS = 1000 * 720 };
typedef enum { MENU_UP, MENU_DOWN, MENU_LEFT, MENU_RIGHT, MENU_TAB_LEFT, MENU_TAB_RIGHT, MENU_ACCEPT, MENU_BACK } MenuMove;

int overlay_open(void);       // The menu is up: the game waits and hears no controls.
void overlay_toggle(void);
void overlay_move(MenuMove move);
void overlay_tick(void);
int overlay_quit_wanted(void);  // Quit was chosen: the window closes as if its close button were pressed.      // Now and then on the window's thread, for what changes by itself.

// The graphics thread's side. Returns 0 if this one isn't up. Copies its pixels, four
// bytes each in the window's order, if they're not of the version given, and updates it.
int overlay_take(int which, uint32_t *pixels, unsigned *version, int *width, int *height);
void overlay_note_frame(void);  // One of the game's pictures was shown.
