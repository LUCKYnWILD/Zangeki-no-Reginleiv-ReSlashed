// Keyboard and mouse for Zangeki no Reginleiv. The same Classic Controller the gamepad plays
// as (pads.c), with the same dodge and the same swings (aim.c):
//   W A S D: move           mouse: the cursor, turning the view at the screen's edges
//   left button: hold and move the mouse quickly to slash    right button: guard
//   Space: jump, and back in the game's menus    E or Enter: choose in menus (its a)
//   Shift: dodge    Q, or the wheel: change weapon    Tab: +    Backspace: -
//   arrow keys: the D-pad
// The mouse is the game's once its window is clicked, and free again in the port's menu or
// in another window.
#include <math.h>
#include <stdatomic.h>
#include <GLFW/glfw3.h>

#include "aim.h"
#include "controllers.h"
#include "input.h"
#include "kbm.h"
#include "port.h"

enum { DODGE_MS = 250, WHEEL_MS = 120, MOVED_MS = 60 };

static _Atomic uint32_t held;  // The Classic Controller's buttons, in pad_map.c's names.
static _Atomic int keys_down[4], dodge_pressed, mouse_slash;
static _Atomic uint64_t wheel_until, moved_at;
static _Atomic float moved_x, moved_y;
enum { W, A, S, D };

int kbm_on(void) {
  int player = controllers_keyboard_player();
  return port_on() && player >= 0 && input_attachment(player) == ATTACHMENT_CLASSIC;
}

static void set(uint32_t button, int down) {
  if (down) atomic_fetch_or(&held, button);
  else atomic_fetch_and(&held, ~button);
}

int kbm_key(int key, int down) {
  switch (key) {
    case GLFW_KEY_W: keys_down[W] = down; return 1;
    case GLFW_KEY_A: keys_down[A] = down; return 1;
    case GLFW_KEY_S: keys_down[S] = down; return 1;
    case GLFW_KEY_D: keys_down[D] = down; return 1;
    case GLFW_KEY_SPACE: set(PAD_B, down); return 1;
    case GLFW_KEY_LEFT_SHIFT: case GLFW_KEY_RIGHT_SHIFT:
      if (down) atomic_store(&dodge_pressed, 1);
      set(PAD_X, down);  // Kept apart from Space until kbm_state, which makes it a jump.
      return 1;
    case GLFW_KEY_E: case GLFW_KEY_ENTER: case GLFW_KEY_KP_ENTER: set(PAD_A, down); return 1;
    case GLFW_KEY_Q: set(PAD_ZR, down); return 1;
    case GLFW_KEY_TAB: set(PAD_PLUS, down); return 1;
    case GLFW_KEY_BACKSPACE: set(PAD_MINUS, down); return 1;
    case GLFW_KEY_UP: set(PAD_UP, down); return 1;
    case GLFW_KEY_DOWN: set(PAD_DOWN, down); return 1;
    case GLFW_KEY_LEFT: set(PAD_LEFT, down); return 1;
    case GLFW_KEY_RIGHT: set(PAD_RIGHT, down); return 1;
  }
  return 0;
}

void kbm_mouse_button(int button, int down) {
  if (button == GLFW_MOUSE_BUTTON_LEFT) set(PAD_R, down), atomic_store(&mouse_slash, down), aim_mouse_slash(down);
  if (button == GLFW_MOUSE_BUTTON_RIGHT) set(PAD_Y, down);
}

void kbm_scroll(double amount) {
  if (amount != 0) atomic_store(&wheel_until, (uint64_t)(glfwGetTime() * 1000) + WHEEL_MS);
}

void kbm_mouse_move(double dx, double dy, int width) {
  if (width <= 0) return;
  aim_mouse((float)(dx / width), (float)(dy / width));
  float size = hypotf((float)dx, (float)dy);
  if (size > 0) {
    atomic_store(&moved_x, (float)(dx / size)), atomic_store(&moved_y, (float)(-dy / size));
    atomic_store(&moved_at, (uint64_t)(glfwGetTime() * 1000));
  }
}

void kbm_let_go(void) {
  atomic_store(&held, 0);
  for (int i = 0; i < 4; i++) keys_down[i] = 0;
  atomic_store(&mouse_slash, 0);
  aim_mouse_slash(0);
}

int kbm_state(PadInput *out, uint64_t now_ms) {
  static uint64_t dodge_until;
  uint32_t buttons = atomic_load(&held);
  float x = (float)(keys_down[D] - keys_down[A]), y = (float)(keys_down[W] - keys_down[S]), size = hypotf(x, y);
  if (size > 1) x /= size, y /= size;
  // Dodge: a jump, backwards when standing still, as the gamepad's RB.
  if (atomic_exchange(&dodge_pressed, 0) && size == 0) dodge_until = now_ms + DODGE_MS;
  if (buttons & PAD_X) buttons = (buttons & ~(uint32_t)PAD_X) | PAD_B;
  if (now_ms < dodge_until) x = 0, y = -1;
  uint64_t clock_ms = (uint64_t)(glfwGetTime() * 1000);
  if (clock_ms < atomic_load(&wheel_until)) buttons |= PAD_ZR;
  out->buttons = buttons;
  out->left[0] = x, out->left[1] = y;
  // While the mouse moves, the game is told the right stick is tilted that way: it lets the
  // cursor move only then. Where the cursor goes is aim.c's.
  int moving = clock_ms - atomic_load(&moved_at) < MOVED_MS;
  out->right[0] = moving ? atomic_load(&moved_x) * 0.35f : 0;
  out->right[1] = moving ? atomic_load(&moved_y) * 0.35f : 0;
  return buttons || size > 0 || moving || now_ms < dodge_until;
}
