// A real remote's pointer, by the port's settings. The game works the pointer out from
// where the remote's camera sees the sensor bar's two lights: their middle says where it
// points, and how far apart they are, how far away it is. So the lights are moved
// together, their middle further from or nearer to the camera's own, and never apart.
//
// Formats are WiiBrew's: basic (10 bytes for four dots, reports 0x36 and 0x37) and
// extended (12, report 0x33). A report of another kind, or full mode's, is left alone.
#include <math.h>
#include <string.h>

#include "port.h"
#include "remote_link.h"

enum { NONE = 1023, WIDTH = 1024, HEIGHT = 768, LOST_REPORTS = 12 };

static void read_dots(const uint8_t *at, int extended, int x[4], int y[4]) {
  for (int i = 0; i < 4; i++) {
    if (extended) {
      const uint8_t *dot = at + i * 3;
      x[i] = dot[0] | ((dot[2] >> 4) & 3) << 8, y[i] = dot[1] | (dot[2] >> 6) << 8;
    } else {
      const uint8_t *pair = at + i / 2 * 5;
      if (i & 1) x[i] = pair[3] | (pair[2] & 3) << 8, y[i] = pair[4] | ((pair[2] >> 2) & 3) << 8;
      else x[i] = pair[0] | ((pair[2] >> 4) & 3) << 8, y[i] = pair[1] | (pair[2] >> 6) << 8;
    }
    if (y[i] >= HEIGHT) x[i] = y[i] = NONE;
  }
}

static void write_dots(uint8_t *at, int extended, const int x[4], const int y[4]) {
  for (int i = 0; i < 4; i++) {
    if (extended) {
      uint8_t *dot = at + i * 3;
      dot[0] = (uint8_t)x[i], dot[1] = (uint8_t)y[i];
      dot[2] = (uint8_t)((dot[2] & 0x0f) | (x[i] >> 8) << 4 | (y[i] >> 8) << 6);
    } else {
      uint8_t *pair = at + i / 2 * 5;
      if (i & 1) pair[3] = (uint8_t)x[i], pair[4] = (uint8_t)y[i], pair[2] = (uint8_t)((pair[2] & 0xf0) | (x[i] >> 8) | (y[i] >> 8) << 2);
      else pair[0] = (uint8_t)x[i], pair[1] = (uint8_t)y[i], pair[2] = (uint8_t)((pair[2] & 0x0f) | (x[i] >> 8) << 4 | (y[i] >> 8) << 6);
    }
  }
}

void link_tune_pointer(int slot, uint8_t *report, uint32_t bytes, LinkSeen *seen) {
  static struct { int known, lost; float x, y; } steady[BLUETOOTH_DEVICES];
  if (bytes >= 3 && report[0] >= 0x30 && report[0] <= 0x37) seen->buttons = (uint16_t)((report[1] & 0x1f) << 8 | (report[2] & 0x9f));
  int extended = report[0] == 0x33, at = extended ? 6 : report[0] == 0x36 ? 3 : report[0] == 0x37 ? 6 : 0;
  if (!at || bytes < (uint32_t)at + (extended ? 12 : 10)) return;
  int x[4], y[4], dots = 0;
  float middle_x = 0, middle_y = 0;
  read_dots(report + at, extended, x, y);
  for (int i = 0; i < 4; i++) if (x[i] != NONE) dots++, middle_x += (float)x[i], middle_y += (float)y[i];
  memcpy(seen->x, x, sizeof x), memcpy(seen->y, y, sizeof y);
  seen->dots = dots, seen->camera_known = 1;
  float speed = (float)port_value(PORT_WII_POINTER_SPEED) / 100, keep = (float)port_value(PORT_WII_POINTER_STEADY) / 100;
  if (!port_on() || (speed == 1 && keep == 0)) return;
  // With one light seen, or stray ones, the middle isn't the bar's: moving the dots by the
  // last good middle's shift keeps them where the game expects the other to be.
  if (dots >= 2) {
    middle_x /= (float)dots, middle_y /= (float)dots;
    if (!steady[slot].known || steady[slot].lost > LOST_REPORTS) steady[slot].x = middle_x, steady[slot].y = middle_y;
    // A quick move is followed at once; only small ones, a hand's shake, are evened out.
    float away = hypotf(middle_x - steady[slot].x, middle_y - steady[slot].y), held = keep * (away < 40 ? 1 - away / 40 : 0);
    steady[slot].x += (middle_x - steady[slot].x) * (1 - held), steady[slot].y += (middle_y - steady[slot].y) * (1 - held);
    steady[slot].known = 1, steady[slot].lost = 0;
  } else {
    if (steady[slot].lost < 1000) steady[slot].lost++;
    if (!dots || !steady[slot].known || steady[slot].lost > LOST_REPORTS) return;
    middle_x = steady[slot].x, middle_y = steady[slot].y;
  }
  int by_x = (int)lroundf(WIDTH / 2 + (steady[slot].x - WIDTH / 2) * speed - middle_x);
  int by_y = (int)lroundf(HEIGHT / 2 + (steady[slot].y - HEIGHT / 2) * speed - middle_y);
  // Together, so both stay in the camera's view and as far apart as they are.
  for (int i = 0; i < 4; i++) {
    if (x[i] == NONE) continue;
    if (x[i] + by_x < 0) by_x = -x[i];
    if (x[i] + by_x > WIDTH - 2) by_x = WIDTH - 2 - x[i];
    if (y[i] + by_y < 0) by_y = -y[i];
    if (y[i] + by_y > HEIGHT - 1) by_y = HEIGHT - 1 - y[i];
  }
  for (int i = 0; i < 4; i++) if (x[i] != NONE) x[i] += by_x, y[i] += by_y;
  write_dots(report + at, extended, x, y);
}
