// Moves Zangeki no Reginleiv's cursor for a gamepad. The game's own way suits a stick that
// reads 32 places and little else: half a tilt already moves nearly as fast as a whole one,
// there are only three speeds below that, and for the first tenth of a second after the
// stick is pushed quickly everything counts ten times over, which throws the cursor across
// the screen. Here it moves as far at each of the game's steps, sixty a second, as the
// stick's whole reading says, up to the speed the player chose.
//
// The game's code calls in (reginleiv/setup.py) with where the cursor was and where it
// would put it on its stack, and goes on to keep it on the screen, turn the view at the
// edges and so on as it always does.
#include <math.h>
#include <stdatomic.h>

#include "aim.h"
#include "cpu.h"
#include "port.h"

// The screen is 1.2 of the cursor's units across and 1 down; both are the same on a 16:9 picture.
#define WIDTH_UNITS 1.2f
#define HEIGHT_UNITS (1.0f * 16 / 9)
enum { NOW_X = 184, NOW_Y = 188, NEXT_X = 336, NEXT_Y = 340 };
enum { KIND = 68, SWORD = 0 };  // In the game's own record of the controller: what weapon the stick is steering.
static const float STEPS = 60, SCREENS_A_SECOND = 1, SCREENS_A_DEGREE = 1 / 30.0f, ZOOMED = 0.6f;

static _Atomic int playing;
static _Atomic float stick_x, stick_y, turn_x, turn_y, swing_x, swing_y;
static _Atomic int swinging;
// The mouse's moves, added up between the game's steps, in millionths of the window's width.
static _Atomic int mouse_dx, mouse_dy, mouse_slash;
enum { MICRO = 1000000 };
void aim_mouse(float dx, float dy) {
  atomic_fetch_add_explicit(&mouse_dx, (int)lrintf(dx * MICRO), memory_order_relaxed);
  atomic_fetch_add_explicit(&mouse_dy, (int)lrintf(dy * MICRO), memory_order_relaxed);
}
void aim_mouse_slash(int held) { atomic_store_explicit(&mouse_slash, held, memory_order_relaxed); }

void aim_set(int on, const float stick[2], const float turning[2], const float *swing) {
  atomic_store_explicit(&stick_x, stick[0], memory_order_relaxed);
  atomic_store_explicit(&stick_y, stick[1], memory_order_relaxed);
  atomic_store_explicit(&turn_x, turning[0], memory_order_relaxed);
  atomic_store_explicit(&turn_y, turning[1], memory_order_relaxed);
  if (swing) {
    atomic_store_explicit(&swing_x, swing[0], memory_order_relaxed);
    atomic_store_explicit(&swing_y, swing[1], memory_order_relaxed);
  }
  atomic_store_explicit(&swinging, swing != 0, memory_order_relaxed);
  atomic_store_explicit(&playing, on, memory_order_relaxed);
}

// With an attack button held, a sword follows the cursor, and strikes only when the cursor is
// thrown: that's what the game's tenfold speed was for. So a quick push throws it here too.
// The game wants half the stick's way within one step, which a thumb going from side to side
// at sixty steps a second seldom does, so it's looked for over a tenth of a second. A stick
// let go, on its way back to the middle, throws nothing.
//
// The game's own throw goes on to the edge of the screen, where the blade meets no one and
// the view turns away. Here a swing goes across the place that was aimed at, as far as just
// inside the picture's edge, so back and forth sweeps the whole screen through the middle and
// the big final slash of a combo still crosses all of it; once the stick is let go the cursor comes back there, too slowly to strike,
// so the next swing goes across the same place. A stick held out for longer aims as usual,
// and still reaches the edges; only half a second of that makes another place the one aimed at.
enum { LOOK_BACK = 6, HELD_OUT = 20, AIMED_ANEW = 30 };
static const float THROW = 0.2f, BACK = 0.06f, REACH_X = 0.75f, REACH_Y = 0.6f;
static const float PUSHED = 0.6f, OUT = 0.45f, AIMED_X = 0.25f, AIMED_Y = 0.2f, MOST_X = 0.56f, MOST_Y = 0.45f;
enum { AIMING, SWINGING, SWUNG };
static struct { int phase, left, waited, since; float x, y, to_x, to_y; } swing_now = {.since = AIMED_ANEW};  // x and y: the place aimed at; the others, where this swing ends.

static float within(float v, float most) { return v < -most ? -most : v > most ? most : v; }

// Goes towards a place by `most` at the farthest.
static void go(float *x, float *y, float to_x, float to_y, float most) {
  float across = to_x - *x, down = to_y - *y, far = hypotf(across, down);
  float part = far > most ? most / far : 1;
  *x += across * part, *y += down * part;
}

// Moves the cursor for a sword. 0 leaves it to the aiming below.
// `x` and `y` are the stick, or the mouse's speed as if it were one; `held`, the attack button.
static int swing(float *cursor_x, float *cursor_y, int sword, float x, float y, int held) {
  static float past[LOOK_BACK][2];
  static int at;
  float size = hypotf(x, y), most = 0;
  for (int i = 0; i < LOOK_BACK; i++) {
    float across = x - past[i][0], up = y - past[i][1];
    if (x * across + y * up > 0) most = fmaxf(most, hypotf(across, up));
  }
  past[at][0] = x, past[at][1] = y, at = (at + 1) % LOOK_BACK;
  if (swing_now.phase != AIMING) swing_now.since = 0;
  else if (swing_now.since < AIMED_ANEW) swing_now.since++;
  if (!sword || (!held && size > OUT)) { swing_now.phase = AIMING; return 0; }
  if (held && size > OUT && most > PUSHED) {
    if (swing_now.since >= AIMED_ANEW) swing_now.x = within(*cursor_x, AIMED_X), swing_now.y = within(*cursor_y, AIMED_Y);
    swing_now.phase = SWINGING, swing_now.left = LOOK_BACK, swing_now.waited = 0;
  }
  if (swing_now.phase == AIMING) return 0;
  if (swing_now.phase == SWINGING) {  // To its end, also when the stick was only flicked.
    if (size > OUT) {
      swing_now.to_x = within(swing_now.x + x / size * REACH_X, MOST_X);
      swing_now.to_y = within(swing_now.y - y / size * REACH_Y, MOST_Y);
    }
    go(cursor_x, cursor_y, swing_now.to_x, swing_now.to_y, THROW);
    if (!--swing_now.left) swing_now.phase = SWUNG;
    return 1;
  }
  if (size > OUT) {
    if (++swing_now.waited > HELD_OUT) swing_now.phase = AIMING;
    return 1;
  }
  go(cursor_x, cursor_y, swing_now.x, swing_now.y, BACK);
  if (*cursor_x == swing_now.x && *cursor_y == swing_now.y) swing_now.phase = AIMING;
  return 1;
}

void aim_cursor(void) {
  if (!port_on() || !atomic_load_explicit(&playing, memory_order_relaxed)) return;
  uint32_t stack = cpu.r[1];
  float x = as_float(rd32(stack + NOW_X)), y = as_float(rd32(stack + NOW_Y));
  // The game sets its copy of the stick to nothing where the cursor is to stay still. Any
  // tilt of the gamepad's reaches it as more than it ignores (pads.c), so nothing means that.
  int free = cpu.f[29] != 0 || cpu.f[28] != 0, sword = rd32(cpu.r[19] + KIND) == SWORD;
  // The mouse moves the cursor as far as it moves, a window's width for the screen's width
  // at 100%. A quick move with the button held is a swing, as a quick push of the stick is:
  // its speed goes to swing() as a stick would, full at the window's width in five sixths of a
  // second, so a flick of the wrist across part of the window is enough: holding the button
  // says a slash is meant. Faster than the game asks of a stick is still a swing; slower aims.
  // The speed is that of the last four steps, as the mouse's reports don't fall evenly into the
  // game's steps, and follows the chosen mouse speed, so a faster mouse needs a smaller flick.
  static int mouse_idle = 1000;
  float mouse_x = atomic_exchange_explicit(&mouse_dx, 0, memory_order_relaxed) / (float)MICRO;
  float mouse_y = atomic_exchange_explicit(&mouse_dy, 0, memory_order_relaxed) / (float)MICRO;
  int mouse_held = atomic_load_explicit(&mouse_slash, memory_order_relaxed);
  mouse_idle = mouse_x != 0 || mouse_y != 0 ? 0 : mouse_idle + 1;
  if (mouse_idle < 30 || mouse_held) {
    static const float FULL = 1 / (STEPS * 5 / 6);  // Window widths a step.
    enum { EVENED = 4 };
    static float last[EVENED][2];
    static int next;
    float scale = (float)port_value(PORT_MOUSE_SPEED) / 100, invert = port_value(PORT_INVERT_Y) ? -1 : 1;
    last[next][0] = mouse_x, last[next][1] = mouse_y, next = (next + 1) % EVENED;
    float even_x = 0, even_y = 0;
    for (int i = 0; i < EVENED; i++) even_x += last[i][0] / EVENED, even_y += last[i][1] / EVENED;
    float speed_x = even_x * scale / FULL, speed_y = -invert * even_y * scale / FULL, size = hypotf(speed_x, speed_y);
    if (size > 1) speed_x /= size, speed_y /= size;
    if (!swing(&x, &y, sword, speed_x, speed_y, mouse_held)) {
      if (cpu.f[31] > 0) scale *= ZOOMED;
      x += WIDTH_UNITS * mouse_x * scale;
      y += WIDTH_UNITS * invert * mouse_y * scale;
    }
  } else if (!swing(&x, &y, sword, atomic_load_explicit(&swing_x, memory_order_relaxed), atomic_load_explicit(&swing_y, memory_order_relaxed),
                    atomic_load_explicit(&swinging, memory_order_relaxed)) && free) {
    float stick = SCREENS_A_SECOND / STEPS * (float)port_value(PORT_CAMERA_SPEED) / 100, turn = SCREENS_A_DEGREE / STEPS;
    if (cpu.f[31] > 0) stick *= ZOOMED, turn *= ZOOMED;  // The view is drawn in, for a bow.
    x += WIDTH_UNITS * (atomic_load_explicit(&stick_x, memory_order_relaxed) * stick + atomic_load_explicit(&turn_x, memory_order_relaxed) * turn);
    y -= HEIGHT_UNITS * (atomic_load_explicit(&stick_y, memory_order_relaxed) * stick + atomic_load_explicit(&turn_y, memory_order_relaxed) * turn);
  }
  wr32(stack + NEXT_X, float_bits(x));
  wr32(stack + NEXT_Y, float_bits(y));
}
