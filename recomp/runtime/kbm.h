// Keyboard and mouse for Zangeki no Reginleiv, played as the Classic Controller a gamepad
// plays as (kbm.c). The window (window.c) hands over keys, buttons and the mouse's moves;
// the controllers' poll (pads.c) takes what they add up to.
#pragma once
#include <stdint.h>
#include "pad_map.h"

int kbm_on(void);  // The keyboard plays, as a Classic Controller: then the window hands over.
int kbm_key(int glfw_key, int down);  // 1 if the key is one of the game's.
void kbm_mouse_button(int glfw_button, int down);
void kbm_scroll(double amount);
void kbm_mouse_move(double dx, double dy, int window_width);  // In the window's pixels.
void kbm_let_go(void);  // Everything up, as when the window loses the keyboard.
// What the keyboard and mouse hold now, as the Classic Controller's buttons in pad_map.c's
// names, and its sticks. Returns whether any of it is in use.
int kbm_state(PadInput *out, uint64_t now_ms);
