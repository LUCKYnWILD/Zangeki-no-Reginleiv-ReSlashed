// The game's window. The Mac needs it created and serviced on the main thread;
// drawing happens on the game's thread.
#ifdef GX_WITH_VULKAN
#include <vulkan/vulkan.h>
#define GLFW_INCLUDE_VULKAN
#else
#define GLFW_INCLUDE_NONE
#endif
#include <GLFW/glfw3.h>
#ifdef _WIN32
void *glfwGetWin32Window(GLFWwindow *);  // Without windows.h, whose names meet this file's.
#endif
#ifdef __APPLE__
#include <objc/message.h>
#include <objc/runtime.h>
#endif
#include <signal.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>

#include "console.h"
#include "controllers.h"
#include "gx_backend.h"
#include "gx_shot.h"
#include "hardware.h"
#include "pads.h"
#include "input.h"
#include "ios.h"
#include "kbm.h"
#include "overlay.h"
#include "port.h"

enum { WINDOW_HEIGHT = 720, POWER_OFF_SECONDS = 5, KEYBOARD_SECONDS = 15 };

static GLFWwindow *window;
static int frame_width, frame_height;

// What each keyboard control presses on the keyboard's player's remote. C and Z work the
// Nunchuk's buttons, and by default the same keys work the Classic Controller's R and ZL;
// each attachment reads only its own.
static const uint32_t control_buttons[KEY_CONTROLS] = {
  [KEY_UP] = BUTTON_UP, [KEY_DOWN] = BUTTON_DOWN, [KEY_LEFT] = BUTTON_LEFT, [KEY_RIGHT] = BUTTON_RIGHT,
  [KEY_A] = BUTTON_A, [KEY_B] = BUTTON_B, [KEY_ONE] = BUTTON_ONE, [KEY_TWO] = BUTTON_TWO, [KEY_PLUS] = BUTTON_PLUS,
  [KEY_MINUS] = BUTTON_MINUS, [KEY_HOME] = BUTTON_HOME, [KEY_L] = BUTTON_CLASSIC_L, [KEY_R] = BUTTON_CLASSIC_R,
  [KEY_ZL] = BUTTON_CLASSIC_ZL, [KEY_ZR] = BUTTON_CLASSIC_ZR, [KEY_C] = BUTTON_NUNCHUK_C, [KEY_Z] = BUTTON_NUNCHUK_Z,
};

// Full screen: F11 or Alt+Enter switch, WII_RECOMP_FULLSCREEN=1 starts in it. The whole
// monitor the window is on, at its own mode, so a TV or a game console box shows the game
// alone; the pointer hides there, as the mouse is only a
// remote's pointer. The window comes back where and as big as it was.
static int fullscreen, windowed_x, windowed_y, windowed_width, windowed_height, aspect_width, aspect_height;

static GLFWmonitor *monitor_of_window(void) {
  int count = 0, x, y, width, height;
  GLFWmonitor **monitors = glfwGetMonitors(&count);
  glfwGetWindowPos(window, &x, &y);
  glfwGetWindowSize(window, &width, &height);
  int center_x = x + width / 2, center_y = y + height / 2;
  for (int i = 0; i < count; i++) {
    int mx, my;
    const GLFWvidmode *mode = glfwGetVideoMode(monitors[i]);
    glfwGetMonitorPos(monitors[i], &mx, &my);
    if (mode && center_x >= mx && center_x < mx + mode->width && center_y >= my && center_y < my + mode->height) return monitors[i];
  }
  return glfwGetPrimaryMonitor();
}

// GLFW's own full screen on Windows keeps the window above every other one, so Alt+Tab
// chose a window that then stayed hidden behind the game. There, full screen is an
// ordinary window without a frame that covers the monitor: whichever is in use is in front.
static int borderless(void) {
#ifdef _WIN32
  return 1;
#else
  return getenv("WII_RECOMP_BORDERLESS") != 0;  // To try it elsewhere.
#endif
}

static void cover_monitor(GLFWmonitor *monitor, const GLFWvidmode *mode) {
  int x, y;
  glfwGetMonitorPos(monitor, &x, &y);
  if (glfwGetWindowAttrib(window, GLFW_MAXIMIZED)) glfwRestoreWindow(window), glfwGetWindowPos(window, &windowed_x, &windowed_y), glfwGetWindowSize(window, &windowed_width, &windowed_height);
  glfwSetWindowAspectRatio(window, GLFW_DONT_CARE, GLFW_DONT_CARE);  // A monitor may have another shape.
  glfwSetWindowAttrib(window, GLFW_DECORATED, GLFW_FALSE);
  glfwSetWindowPos(window, x, y);
  glfwSetWindowSize(window, mode->width, mode->height);
  glfwSetWindowPos(window, x, y);  // Again, as Windows may move a window it finds too large.
}

static void uncover_monitor(void) {
  glfwSetWindowAttrib(window, GLFW_DECORATED, GLFW_TRUE);
  glfwSetWindowSize(window, windowed_width, windowed_height);
  glfwSetWindowPos(window, windowed_x, windowed_y);
  glfwSetWindowAspectRatio(window, aspect_width, aspect_height);
}

static void set_fullscreen(int on) {
  if (on == fullscreen) return;
  if (on) {
    glfwGetWindowPos(window, &windowed_x, &windowed_y);
    glfwGetWindowSize(window, &windowed_width, &windowed_height);
    GLFWmonitor *monitor = monitor_of_window();
    const GLFWvidmode *mode = monitor ? glfwGetVideoMode(monitor) : 0;
    if (!mode) return;
    if (borderless()) cover_monitor(monitor, mode);
    else glfwSetWindowMonitor(window, monitor, 0, 0, mode->width, mode->height, mode->refreshRate);
    int width, height;
    glfwGetWindowSize(window, &width, &height);
    fprintf(stderr, "window: full screen, %dx%d on a %dx%d display at %d Hz\n", width, height, mode->width, mode->height, mode->refreshRate);
    glfwSetInputMode(window, GLFW_CURSOR, GLFW_CURSOR_HIDDEN);
  } else {
    if (borderless()) uncover_monitor();
    else glfwSetWindowMonitor(window, 0, windowed_x, windowed_y, windowed_width, windowed_height, GLFW_DONT_CARE);
    glfwSetInputMode(window, GLFW_CURSOR, GLFW_CURSOR_NORMAL);
  }
  fullscreen = on;
}

static void on_key(GLFWwindow *from, int key, int scancode, int action, int mods) {
  (void)from; (void)scancode;
  if (overlay_open() && action != GLFW_RELEASE) {
    static const struct { int key; MenuMove move; } moves[] = {
      {GLFW_KEY_UP, MENU_UP}, {GLFW_KEY_DOWN, MENU_DOWN}, {GLFW_KEY_LEFT, MENU_LEFT}, {GLFW_KEY_RIGHT, MENU_RIGHT},
      {GLFW_KEY_W, MENU_UP}, {GLFW_KEY_S, MENU_DOWN}, {GLFW_KEY_A, MENU_LEFT}, {GLFW_KEY_D, MENU_RIGHT}, {GLFW_KEY_Q, MENU_TAB_LEFT}, {GLFW_KEY_E, MENU_TAB_RIGHT},
      {GLFW_KEY_SPACE, MENU_ACCEPT}, {GLFW_KEY_ESCAPE, MENU_BACK}, {GLFW_KEY_F1, MENU_BACK}};
    if (key == GLFW_KEY_TAB) { overlay_move(mods & GLFW_MOD_SHIFT ? MENU_TAB_LEFT : MENU_TAB_RIGHT); return; }
    if (key == GLFW_KEY_ENTER && !(mods & GLFW_MOD_ALT)) { overlay_move(MENU_ACCEPT); return; }
    for (size_t i = 0; i < sizeof moves / sizeof *moves; i++) {
      if (moves[i].key == key) { overlay_move(moves[i].move); return; }
    }
  }
  if (action == GLFW_REPEAT) return;
  if (action == GLFW_PRESS && (key == GLFW_KEY_F1 || key == GLFW_KEY_ESCAPE) && port_on()) { overlay_toggle(); return; }
  if (action == GLFW_PRESS && (key == GLFW_KEY_F11 || (key == GLFW_KEY_ENTER && (mods & GLFW_MOD_ALT)))) {
    if (port_on()) port_choose(PORT_FULLSCREEN, !fullscreen);  // Done by window_run, as when the menu asks.
    else set_fullscreen(!fullscreen);
    return;
  }
  if (action == GLFW_PRESS && key == GLFW_KEY_F12) {  // A picture of the game, as it drew it.
    static int number;
    char path[64];
    FILE *taken;
    do {
      snprintf(path, sizeof path, "screenshot-%03d.bmp", ++number);
      taken = fopen(path, "rb");
      if (taken) fclose(taken);
    } while (taken && number < 999);
    gx_shot(path);
    fprintf(stderr, "window: saving %s\n", path);
    return;
  }
  if (overlay_open() && action == GLFW_PRESS) return;  // Keys let go still reach the game, so none stays held.
  if (kbm_on()) { kbm_key(key, action == GLFW_PRESS); return; }
  int down = action == GLFW_PRESS, player = controllers_keyboard_player();
  KeyControl controls[KEY_CONTROLS];
  int count = controllers_controls_for(key, controls, KEY_CONTROLS);
  // The stick keys tilt the Classic Controller's left stick, which games such as Mario
  // Kart steer with, and the Nunchuk's.
  static int stick[4];
  static float lean_x, lean_y;
  for (int i = 0; i < count; i++) {
    KeyControl control = controls[i];
    if (control_buttons[control] && player >= 0) input_hold(player, control_buttons[control], down);
    if (control >= KEY_STICK_UP && control <= KEY_STICK_RIGHT && player >= 0) {
      stick[control - KEY_STICK_UP] = down;
      float x = (float)(stick[KEY_STICK_RIGHT - KEY_STICK_UP] - stick[KEY_STICK_LEFT - KEY_STICK_UP]);
      float y = (float)(stick[0] - stick[KEY_STICK_DOWN - KEY_STICK_UP]);
      input_stick(player, x, y);
      input_nunchuk_stick(player, x, y);
    }
    if (control == KEY_SHAKE && down && player >= 0) input_shake(player);
    // The next attachment: none, a Nunchuk, a Classic Controller.
    if (control == KEY_NEXT_ATTACHMENT && down && player >= 0) {
      input_attach(player, (Attachment)((input_attachment(player) + 1) % ATTACHMENT_KINDS));
    }
    if (control == KEY_MOTIONPLUS && down && player >= 0) input_attach_motionplus(player, !input_motionplus(player));
    if (control == KEY_BOARD && down) input_board_toggle();
    if (control == KEY_LEAN_LEFT) lean_x = down ? -0.6f : 0;
    if (control == KEY_LEAN_RIGHT) lean_x = down ? 0.6f : 0;
    if (control == KEY_LEAN_FORWARD) lean_y = down ? 0.6f : 0;
    if (control == KEY_LEAN_BACK) lean_y = down ? -0.6f : 0;
    if (control >= KEY_LEAN_LEFT && control <= KEY_LEAN_BACK) input_board_nudge(lean_x, lean_y);
  }
}

// A control script drives the remote alone, so a stray mouse can't move or click it.
static int scripted(void) { return getenv("WII_RECOMP_CONTROL") != 0; }

// With the keyboard and mouse as a Classic Controller, the mouse is the game's once its
// window is clicked: hidden, and moving the cursor by how far it goes. The port's menu, or
// another window, gives it back; closing the menu takes it again.
static int mouse_taken, mouse_wanted;
static double mouse_last_x, mouse_last_y;

static void take_mouse(int take) {
  if (take == mouse_taken) return;
  mouse_taken = take;
  if (take && glfwRawMouseMotionSupported()) glfwSetInputMode(window, GLFW_RAW_MOUSE_MOTION, GLFW_TRUE);
  glfwSetInputMode(window, GLFW_CURSOR, take ? GLFW_CURSOR_DISABLED : GLFW_CURSOR_NORMAL);
  glfwGetCursorPos(window, &mouse_last_x, &mouse_last_y);
  if (!take) kbm_let_go();
  fprintf(stderr, "window: the mouse is %s\n", take ? "the game's" : "free");
}

static void keep_mouse(void) {
  if (!kbm_on()) { take_mouse(0); return; }
  static int was_focused = 1;
  int focused = glfwGetWindowAttrib(window, GLFW_FOCUSED), playing = !overlay_open() && focused;
  if (!focused) mouse_wanted = 0;
  if (was_focused && !focused) kbm_let_go();  // Keys let go in another window never come here.
  was_focused = focused;
  take_mouse(playing && mouse_wanted);
}

static void on_scroll(GLFWwindow *from, double x, double y) {
  (void)from; (void)x;
  if (mouse_taken) kbm_scroll(y);
}

static void on_mouse_move(GLFWwindow *from, double x, double y) {
  if (kbm_on()) {
    if (mouse_taken) {
      int width, height;
      glfwGetWindowSize(from, &width, &height);
      kbm_mouse_move(x - mouse_last_x, y - mouse_last_y, width);
    }
    mouse_last_x = x, mouse_last_y = y;
    return;
  }
  int width, height;
  glfwGetWindowSize(from, &width, &height);
  int player = controllers_mouse_player();
  if (player >= 0 && controllers_player(player)->pointer & POINTER_MOUSE) {
    input_pointer(player, (float)(x / width * 2 - 1), (float)(y / height * 2 - 1));
  }
}

static void on_mouse_button(GLFWwindow *from, int button, int action, int mods) {
  (void)from; (void)mods;
  if (overlay_open()) return;
  if (kbm_on()) {
    if (!mouse_taken && action == GLFW_PRESS) mouse_wanted = 1, keep_mouse();  // This click takes the mouse, and does nothing else.
    else if (mouse_taken) kbm_mouse_button(button, action == GLFW_PRESS);
    return;
  }
  if (scripted()) return;
  int player = controllers_mouse_player();
  if (player >= 0 && button == GLFW_MOUSE_BUTTON_LEFT) input_hold(player, BUTTON_A, action == GLFW_PRESS);
  if (player >= 0 && button == GLFW_MOUSE_BUTTON_RIGHT) input_hold(player, BUTTON_B, action == GLFW_PRESS);
}

// A Mac slows down a program whose window is covered or out of sight, which stretches
// the game's waits from milliseconds to a tenth of a second and drops it to 10 fps.
// A game keeps its own time with sound playing, as a console does, so it says so.
static void stay_awake(void) {
#ifdef __APPLE__
  // NSActivityUserInitiatedAllowingIdleSystemSleep and NSActivityLatencyCritical.
  const unsigned long long ACTIVITY_USER_INITIATED = 0x00FFFFFFULL & ~(1ULL << 20), ACTIVITY_LATENCY_CRITICAL = 0xFF00000000ULL;
  id info = ((id (*)(id, SEL))objc_msgSend)((id)objc_getClass("NSProcessInfo"), sel_registerName("processInfo"));
  id reason = ((id (*)(id, SEL, const char *))objc_msgSend)((id)objc_getClass("NSString"), sel_registerName("stringWithUTF8String:"), "running a game");
  id activity = ((id (*)(id, SEL, unsigned long long, id))objc_msgSend)(info, sel_registerName("beginActivityWithOptions:reason:"),
                                                                       ACTIVITY_USER_INITIATED | ACTIVITY_LATENCY_CRITICAL, reason);
  ((id (*)(id, SEL))objc_msgSend)(activity, sel_registerName("retain"));  // Held for as long as the program runs.
#endif
}

void window_create(void) {
#ifdef GX_WITH_VULKAN
  // GLFW looks for the Vulkan loader on its own, and on the Mac it doesn't find
  // Homebrew's, so it's handed the one the console is linked with. GLFW 3.3, which
  // Ubuntu 24.04 still ships, has no such call and finds the system's loader itself.
#if GLFW_VERSION_MAJOR > 3 || (GLFW_VERSION_MAJOR == 3 && GLFW_VERSION_MINOR >= 4)
  glfwInitVulkanLoader(vkGetInstanceProcAddr);
#endif
#endif
#ifdef __APPLE__
  // In a Mac app GLFW would make Contents/Resources the working folder, and paths on the
  // command line, which the console restarts itself with, are where it was started from.
  glfwInitHint(GLFW_COCOA_CHDIR_RESOURCES, GLFW_FALSE);
#endif
  if (!glfwInit()) { fprintf(stderr, "stop: no window system\n"); exit(10); }
  stay_awake();
  gx_backend_choose();
  gx_backend->window_prepare();
  glfwWindowHint(GLFW_AUTO_ICONIFY, GLFW_FALSE);  // Full screen stays put behind Alt+Tab, as a borderless window does.
  glfwWindowHint(GLFW_COCOA_RETINA_FRAMEBUFFER, GLFW_FALSE);  // The game draws 640x456; 4x the pixels adds cost, not detail.
  // The console's own setting says whether the TV is widescreen (IPL.AR), and games draw
  // for it, so the window has that shape and keeps it when resized.
  uint8_t widescreen = 0;
  files_system_setting("IPL.AR", &widescreen, 1);
  aspect_width = widescreen ? 16 : 4, aspect_height = widescreen ? 9 : 3;
  const char *title_name = getenv("WII_RECOMP_WINDOW_TITLE");
  int rows = getenv("WII_RECOMP_WINDOW_HEIGHT") ? atoi(getenv("WII_RECOMP_WINDOW_HEIGHT")) : WINDOW_HEIGHT;
  window = glfwCreateWindow(rows * aspect_width / aspect_height, rows, title_name ? title_name : "Wii Recomp", 0, 0);
  if (!window) { fprintf(stderr, "stop: no window\n"); exit(10); }
  glfwSetWindowAspectRatio(window, aspect_width, aspect_height);
  glfwSetKeyCallback(window, on_key);
  glfwSetCursorPosCallback(window, on_mouse_move);
  glfwSetMouseButtonCallback(window, on_mouse_button);
  glfwSetScrollCallback(window, on_scroll);
  gx_backend->window_ready(window);
  // WII_RECOMP_FRONT=1 brings the window to the front as it opens, for a game started by
  // a tool rather than by hand: a Mac slows a program whose window isn't the one in use.
  const char *front = getenv("WII_RECOMP_FRONT");
  if (front && front[0] && front[0] != '0') glfwFocusWindow(window);
  const char *wanted = getenv("WII_RECOMP_FULLSCREEN");
  if (wanted && wanted[0] && wanted[0] != '0') set_fullscreen(1);
}

struct GLFWwindow *window_handle(void) { return window; }

void window_refresh_size(void) { glfwGetFramebufferSize(window, &frame_width, &frame_height); }

void window_size(int *width, int *height) {
  if (!frame_width) window_refresh_size();
  *width = frame_width;
  *height = frame_height;
}

// Closing the window is pressing the power button: the program turns the console off
// its own way, writing what it needs to. One that doesn't listen, or takes too long,
// has its power cut, with open files written out as IOS would.
//
// SIGTERM and SIGINT press it too, so a computer that is only the console (such as a
// Raspberry Pi started by recomp/tools/pi_setup.sh) turns off as the Wii does when the
// system stops it. The window wakes every 50 ms at most to see the flag; a second signal
// is the system's default, which ends the console at once.
static volatile sig_atomic_t stop_signal;

static void on_stop_signal(int number) {
  stop_signal = number;
  signal(number, SIG_DFL);
}

// A window opened by the launcher can come up in front and still not have the keyboard, so
// no key reached the game: Windows gives it to a new program only while the one that
// started it has it. It's asked for until it's had once, and never after, so changing to
// another window stays the player's choice.
static void take_keyboard(void) {
  static int settled, was = -1;
  static double next;
  if (!port_on() || scripted()) return;
  int focused = glfwGetWindowAttrib(window, GLFW_FOCUSED);
  if (focused != was) fprintf(stderr, "window: %s\n", focused ? "has the keyboard" : "doesn't have the keyboard");
  was = focused;
  settled |= focused || glfwGetTime() > KEYBOARD_SECONDS;
  if (settled || glfwGetTime() < next) return;
  next = glfwGetTime() + 0.5;
#ifdef _WIN32
  win_to_front(glfwGetWin32Window(window));
#else
  glfwFocusWindow(window);
#endif
}

void window_run(void) {
  signal(SIGTERM, on_stop_signal);
  signal(SIGINT, on_stop_signal);
  while (!glfwWindowShouldClose(window) && !stop_signal && !(port_on() && overlay_quit_wanted())) {
    glfwWaitEventsTimeout(pads_wait_seconds());
    pads_poll();
    if (port_on() && port_value(PORT_FULLSCREEN) != fullscreen) set_fullscreen(port_value(PORT_FULLSCREEN));
    overlay_tick();
    take_keyboard();
    if (port_on()) keep_mouse();
  }
  if (stop_signal) fprintf(stderr, "console: asked to stop (signal %d)\n", (int)stop_signal);
  else if (port_on() && overlay_quit_wanted()) fprintf(stderr, "console: Quit was chosen in the menu\n");
  else fprintf(stderr, "console: the window was asked to close\n");  // By the window system: its close button, or a program closing it.
  if (power_button_press()) {
    fprintf(stderr, "console: the power button is pressed\n");
    for (double until = glfwGetTime() + POWER_OFF_SECONDS; glfwGetTime() < until;) {
      glfwWaitEventsTimeout(0.05);
      pads_poll();
    }
    fprintf(stderr, "console: the program didn't turn off within %d seconds\n", POWER_OFF_SECONDS);
  }
  console_power_off("off");
}
