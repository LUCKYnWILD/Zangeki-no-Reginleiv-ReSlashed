// The settings menu and the frame rate counter (overlay.h).
#include <pthread.h>
#include <stdatomic.h>
#include <stdio.h>
#include <string.h>

#include "gx_backend.h"
#include "input.h"
#include "overlay.h"
#include "port.h"
#include "remote_link.h"
#include "timeline.h"

enum { WIDTH = 1000, HEIGHT = 720, ROW = 56, FIRST_ROW = 150, MARGIN = 40, FIRST_CHARACTER = 32, CHARACTERS = 95, FPS_WIDTH = 460, FPS_HEIGHT = 44 };
enum { BACK = 0x1a070a, RED = 0xc8141e, TEXT = 0xf6f0ee, DIM = 0xcbb8b4, GOLD = 0xf2c879, LINE = 0x7a1a20, SHADOW = 0x080203 };

extern const unsigned char data_menu_font[];
typedef struct { uint32_t at; uint16_t width, advance; } Glyph;
typedef struct { uint32_t height, bytes; const Glyph *glyphs; const uint8_t *pixels; } Font;

static const PortSetting picture[] = {PORT_RESOLUTION, PORT_SMOOTHING, PORT_TEXTURE_FILTER, PORT_FULLSCREEN, PORT_SHOW_FPS};
static const PortSetting gamepad[] = {PORT_CAMERA_SPEED, PORT_STICK_CURVE, PORT_STICK_DEADZONE, PORT_INVERT_Y, PORT_GYRO, PORT_GYRO_SPEED, PORT_RUMBLE};
static const PortSetting remote[] = {PORT_WII_POINTER_SPEED, PORT_WII_POINTER_STEADY, PORT_SENSOR_BAR, PORT_REMOTE_SPEAKER};
static const PortSetting mouse[] = {PORT_MOUSE_SPEED};
static const PortSetting other[] = {PORT_CONTROLS, PORT_DIAGNOSTICS};
#define TAB(name, list) {name, list, sizeof list / sizeof *list}
static const struct { const char *name; const PortSetting *settings; int count; } tabs[] = {
  TAB("Picture", picture), TAB("Gamepad", gamepad), TAB("Wii Remote", remote), TAB("Keyboard", mouse), TAB("Other", other), {"Quit", 0, 1}};
enum { TABS = sizeof tabs / sizeof *tabs, QUIT_TAB = TABS - 1, KEYBOARD_TAB = 3 };
static _Atomic int quit_wanted;
int overlay_quit_wanted(void) { return atomic_load(&quit_wanted); }

static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;
static struct { uint32_t pixels[OVERLAY_MOST_PIXELS]; int width, height; unsigned version; } drawn[OVERLAYS];
static _Atomic int menu_open;
static int opened_once;
static int tab, row;
static _Atomic unsigned shown;
enum { HINT_SECONDS = 12 };  // How long the counter's place says how to open the menu, once the game draws.
static _Atomic int hinting;

static Font font_of(int large) {
  const unsigned char *at = data_menu_font;
  for (;; large--) {
    Font font;
    memcpy(&font.height, at, 4);
    memcpy(&font.bytes, at + 4, 4);
    font.glyphs = (const Glyph *)(at + 8);
    font.pixels = at + 8 + CHARACTERS * sizeof(Glyph);
    if (!large) return font;
    at = font.pixels + font.bytes;
  }
}

static void fill(uint32_t *to, int stride, int x, int y, int width, int height, uint32_t color) {
  for (int j = y; j < y + height; j++) for (int i = x; i < x + width; i++) to[j * stride + i] = color;
}

static uint32_t mix(uint32_t under, uint32_t over, uint32_t amount) {
  uint32_t out = 0;
  for (int shift = 0; shift < 24; shift += 8) {
    uint32_t a = (under >> shift) & 255, b = (over >> shift) & 255;
    out |= ((a * (255 - amount) + b * amount) / 255) << shift;
  }
  return out;
}

// The same with what's under it showing through: 255 hides it.
static void shade(uint32_t *to, int x, int y, int width, int height, uint32_t color, uint32_t amount) {
  for (int j = y; j < y + height; j++) for (int i = x; i < x + width; i++) to[j * WIDTH + i] = mix(to[j * WIDTH + i], color, amount);
}

// The picture behind the menu: app/menu-background.bmp, 24 bits a pixel at the menu's own
// size and already as dark as text needs. Any other can be put there. Without it, a plain color.
static const uint32_t *background(void) {
  static uint32_t pixels[WIDTH * HEIGHT];
  static int looked;
  if (looked) return pixels;
  looked = 1;
  fill(pixels, WIDTH, 0, 0, WIDTH, HEIGHT, BACK);
  FILE *file = fopen("app/menu-background.bmp", "rb");
  if (!file) return pixels;
  uint8_t head[54], row[WIDTH * 3];
  int32_t from, width, height;
  uint16_t depth;
  if (fread(head, 1, sizeof head, file) == sizeof head && head[0] == 'B' && head[1] == 'M') {
    memcpy(&from, head + 10, 4), memcpy(&width, head + 18, 4), memcpy(&height, head + 22, 4), memcpy(&depth, head + 28, 2);
    if (width == WIDTH && height == HEIGHT && depth == 24 && !fseek(file, from, SEEK_SET)) {
      for (int y = HEIGHT - 1; y >= 0 && fread(row, 1, sizeof row, file) == sizeof row; y--) {
        for (int x = 0; x < WIDTH; x++) pixels[y * WIDTH + x] = row[x * 3] | (uint32_t)row[x * 3 + 1] << 8 | (uint32_t)row[x * 3 + 2] << 16;
      }
    } else {
      fprintf(stderr, "menu: app/menu-background.bmp must be %d by %d with 24 bits a pixel\n", WIDTH, HEIGHT);
    }
  }
  fclose(file);
  return pixels;
}

static int text_width(const char *text, int large) {
  Font font = font_of(large);
  int width = 0;
  for (; *text; text++) if (*text >= FIRST_CHARACTER && *text < FIRST_CHARACTER + CHARACTERS) width += font.glyphs[*text - FIRST_CHARACTER].advance;
  return width;
}

static int put_plain(uint32_t *to, int stride, int most, int x, int y, const char *text, int large, uint32_t color) {
  Font font = font_of(large);
  for (; *text; text++) {
    if (*text < FIRST_CHARACTER || *text >= FIRST_CHARACTER + CHARACTERS) continue;
    const Glyph *glyph = &font.glyphs[*text - FIRST_CHARACTER];
    for (uint32_t j = 0; j < font.height; j++) {
      for (int i = 0; i < glyph->width; i++) {
        uint8_t amount = font.pixels[glyph->at + j * glyph->width + (uint32_t)i];
        int at = x - 2 + i;
        if (amount && at >= 0 && at < stride && y + (int)j < most) {
          uint32_t *pixel = &to[(y + (int)j) * stride + at];
          *pixel = mix(*pixel, color, amount);
        }
      }
    }
    x += glyph->advance;
  }
  return x;
}

// With a shadow, as there may be a picture behind it.
static int put_text(uint32_t *to, int stride, int most, int x, int y, const char *text, int large, uint32_t color) {
  put_plain(to, stride, most, x + 2, y + 2, text, large, SHADOW);
  put_plain(to, stride, most, x + 1, y + 1, text, large, SHADOW);
  return put_plain(to, stride, most, x, y, text, large, color);
}

// Words that don't fit go on the next line.
static void put_wrapped(uint32_t *to, int x, int y, int width, const char *text, uint32_t color) {
  char line[200] = "";
  while (*text) {
    size_t word = strcspn(text, " ");
    char longer[200];
    snprintf(longer, sizeof longer, "%s%s%.*s", line, *line ? " " : "", (int)word, text);
    if (*line && text_width(longer, 0) > width) {
      put_text(to, WIDTH, HEIGHT, x, y, line, 0, color);
      y += 36;
      snprintf(line, sizeof line, "%.*s", (int)word, text);
    } else {
      snprintf(line, sizeof line, "%s", longer);
    }
    text += word;
    while (*text == ' ') text++;
  }
  put_text(to, WIDTH, HEIGHT, x, y, line, 0, color);
}

// What a real remote sees and says, so a DolphinBar can be checked without the game.
static void draw_remote_state(uint32_t *to, int y) {
  LinkSeen seen = link_seen(0);
  char line[160];
  const uint32_t box_x = WIDTH - MARGIN - 256;
  fill(to, WIDTH, (int)box_x, y, 256, 192, 0x0a0c10);
  if (!link_linked(0)) {
    put_wrapped(to, MARGIN, y, 620, link_mode() == LINK_SIMULATED ? "Set Controls to Automatic or Wii Remote on the Other page to use one."
                                    : "No Wii Remote is connected. Put the DolphinBar in mode 4 and press SYNC on it and on the remote.", DIM);
    return;
  }
  put_text(to, WIDTH, HEIGHT, MARGIN, y, "Wii Remote connected", 0, GOLD);
  snprintf(line, sizeof line, "Buttons held: %04x", seen.buttons);
  put_text(to, WIDTH, HEIGHT, MARGIN, y + 40, line, 0, TEXT);
  if (!seen.camera_known) snprintf(line, sizeof line, "Camera: not in use by the game yet");
  else snprintf(line, sizeof line, "Camera: sees %d of the bar's 2 lights", seen.dots > 2 ? 2 : seen.dots);
  put_text(to, WIDTH, HEIGHT, MARGIN, y + 80, line, 0, seen.camera_known && seen.dots < 2 ? GOLD : TEXT);
  for (int i = 0; i < 4; i++) {
    if (seen.x[i] >= 1023) continue;
    int x = (int)box_x + (1023 - seen.x[i]) / 4, down = y + seen.y[i] / 4;
    fill(to, WIDTH, x > (int)box_x + 250 ? (int)box_x + 250 : x, down > y + 186 ? y + 186 : down, 6, 6, GOLD);
  }
}

static void draw_menu(void) {
  static uint32_t work[WIDTH * HEIGHT];
  memcpy(work, background(), sizeof work);
  shade(work, 0, 0, WIDTH, 72, SHADOW, 130);
  // The title on a red band cut at a slant, as the game's own title is.
  int band = MARGIN + text_width("Settings", 1) + 24;
  for (int y = 0; y < 72; y++) {
    shade(work, 0, y, band + 36 - y / 2, 1, RED, 235);
    shade(work, band + 46 - y / 2, y, 6, 1, RED, 235);
  }
  put_text(work, WIDTH, HEIGHT, MARGIN, 12, "Settings", 1, TEXT);
  const char *paused = "The game is paused";
  put_text(work, WIDTH, HEIGHT, WIDTH - MARGIN - text_width(paused, 0), 20, paused, 0, DIM);
  int x = MARGIN;
  for (int t = 0; t < TABS; t++) {
    int width = text_width(tabs[t].name, 0);
    put_text(work, WIDTH, HEIGHT, x, 90, tabs[t].name, 0, t == tab ? TEXT : DIM);
    if (t == tab) fill(work, WIDTH, x, 130, width, 4, RED);
    x += width + 48;
  }
  shade(work, 0, 134, WIDTH, 552 - 134, SHADOW, 60);
  fill(work, WIDTH, 0, 134, WIDTH, 1, LINE);
  int restart = 0;
  for (int r = 0; r < tabs[tab].count && tab != QUIT_TAB; r++) {
    PortSetting setting = tabs[tab].settings[r];
    const PortChoices *s = &port_settings[setting];
    int y = FIRST_ROW + r * ROW, choice = port_choice(setting), changed = s->needs_restart && port_changed(setting);
    if (r == row) shade(work, 16, y, WIDTH - 32, ROW - 6, RED, 120), fill(work, WIDTH, 16, y, 6, ROW - 6, RED);
    put_text(work, WIDTH, HEIGHT, MARGIN, y + 7, s->label, 0, TEXT);
    char value[64];
    snprintf(value, sizeof value, "%s%s", s->choices[choice].label, changed ? " *" : "");
    int width = text_width(value, 0), right = WIDTH - MARGIN - 40;
    put_text(work, WIDTH, HEIGHT, right - width, y + 7, value, 0, r == row ? GOLD : TEXT);
    if (r == row) {
      put_text(work, WIDTH, HEIGHT, right + 18, y + 7, ">", 0, choice + 1 < s->count ? GOLD : LINE);
      put_text(work, WIDTH, HEIGHT, right - width - 34, y + 7, "<", 0, choice ? GOLD : LINE);
    }
  }
  shade(work, 0, 552, WIDTH, HEIGHT - 552, SHADOW, 110);
  for (int s = 0; s < PORT_SETTINGS; s++) restart |= port_settings[s].needs_restart && port_changed((PortSetting)s);
  if (tab == QUIT_TAB) {
    shade(work, 16, FIRST_ROW, WIDTH - 32, ROW - 6, RED, 120), fill(work, WIDTH, 16, FIRST_ROW, 6, ROW - 6, RED);
    put_text(work, WIDTH, HEIGHT, MARGIN, FIRST_ROW + 7, "Quit the game", 0, TEXT);
    const char *how = "A or Enter";
    put_text(work, WIDTH, HEIGHT, WIDTH - MARGIN - text_width(how, 0), FIRST_ROW + 7, how, 0, GOLD);
    put_wrapped(work, MARGIN, 562, WIDTH - MARGIN * 2, "Closes the game. Anything you haven't saved in the game is lost.", DIM);
  } else if (tab == KEYBOARD_TAB) {
    static const char *const keys[][2] = {
      {"W A S D", "Move"}, {"Mouse", "Aim; the view turns at the edges"}, {"Left button", "Hold and move the mouse quickly to slash"},
      {"Right button", "Guard"}, {"Space", "Jump, and back in menus"}, {"E or Enter", "Choose in menus"}, {"Shift", "Dodge"},
      {"Q or the wheel", "Change weapon"}, {"Tab, Backspace", "+ and -"}, {"Arrow keys", "D-pad"}};
    int y = FIRST_ROW + ROW + 6;
    for (size_t k = 0; k < sizeof keys / sizeof *keys; k++, y += 30) {
      put_text(work, WIDTH, HEIGHT, MARGIN, y, keys[k][0], 0, GOLD);
      put_text(work, WIDTH, HEIGHT, MARGIN + 250, y, keys[k][1], 0, TEXT);
    }
    put_wrapped(work, MARGIN, 562, WIDTH - MARGIN * 2, "Click in the game to use the mouse. Invert aiming up/down, on the Gamepad page, turns the mouse too.", DIM);
  } else if (tab == 2) draw_remote_state(work, FIRST_ROW + tabs[tab].count * ROW + 8);
  else put_wrapped(work, MARGIN, 562, WIDTH - MARGIN * 2, port_settings[tabs[tab].settings[row]].help, DIM);
  fill(work, WIDTH, 0, 652, WIDTH, 1, LINE);
  put_text(work, WIDTH, HEIGHT, MARGIN, 668, restart ? "* changes the next time the game starts" : "Arrows or D-pad change.  Tab, LB, RB: page.  Esc, B: close.", 0, restart ? GOLD : DIM);
  fill(work, WIDTH, 0, 0, WIDTH, 3, RED), fill(work, WIDTH, 0, HEIGHT - 3, WIDTH, 3, RED);
  fill(work, WIDTH, 0, 0, 3, HEIGHT, RED), fill(work, WIDTH, WIDTH - 3, 0, 3, HEIGHT, RED);
  pthread_mutex_lock(&lock);
  memcpy(drawn[OVERLAY_MENU].pixels, work, sizeof work);
  drawn[OVERLAY_MENU].width = WIDTH, drawn[OVERLAY_MENU].height = HEIGHT, drawn[OVERLAY_MENU].version++;
  pthread_mutex_unlock(&lock);
}

int overlay_open(void) { return atomic_load_explicit(&menu_open, memory_order_acquire); }

void overlay_toggle(void) {
  if (!port_on()) return;
  if (!overlay_open()) draw_menu(), opened_once = 1;
  fprintf(stderr, "menu: %s\n", overlay_open() ? "closed" : "opened");
  atomic_store_explicit(&menu_open, !overlay_open(), memory_order_release);
}

void overlay_move(MenuMove move) {
  if (!overlay_open()) return;
  if (tab == QUIT_TAB) {
    if (move == MENU_ACCEPT) {
      fprintf(stderr, "menu: quit\n");
      atomic_store(&quit_wanted, 1);
      overlay_toggle();  // The game goes on, so it can hear the power button and stop as it would.
      return;
    }
    if (move != MENU_TAB_LEFT && move != MENU_TAB_RIGHT && move != MENU_BACK) return;
  }
  PortSetting setting = tab == QUIT_TAB ? 0 : tabs[tab].settings[row];
  int count = port_settings[setting].count, choice = port_choice(setting);
  switch (move) {
    case MENU_UP: row = (row + tabs[tab].count - 1) % tabs[tab].count; break;
    case MENU_DOWN: row = (row + 1) % tabs[tab].count; break;
    case MENU_LEFT: port_choose(setting, choice - 1); break;
    case MENU_RIGHT: port_choose(setting, choice + 1); break;
    case MENU_ACCEPT: port_choose(setting, (choice + 1) % count); break;
    case MENU_TAB_LEFT: tab = (tab + TABS - 1) % TABS, row = 0; break;
    case MENU_TAB_RIGHT: tab = (tab + 1) % TABS, row = 0; break;
    case MENU_BACK: overlay_toggle(); return;
  }
  draw_menu();
}

void overlay_note_frame(void) { atomic_fetch_add_explicit(&shown, 1, memory_order_relaxed); }

void overlay_tick(void) {
  if (!port_on()) return;
  static uint64_t last_counted, last_drawn;
  uint64_t now = host_nanoseconds();
  if (overlay_open() && tab == 2 && now - last_drawn > 50000000) last_drawn = now, draw_menu();
  if (now - last_counted < 500000000) return;
  double seconds = (double)(now - last_counted) / 1e9;
  last_counted = now;
  unsigned count = atomic_exchange(&shown, 0);
  static double shown_for;
  if (count) shown_for += seconds;
  int hint = shown_for < HINT_SECONDS && !opened_once, fps = port_value(PORT_SHOW_FPS);
  atomic_store(&hinting, hint);
  if (!hint && !fps) return;
  char text[64] = "";
  if (fps) snprintf(text, sizeof text, "%.0f fps%s", count / seconds, hint ? "    " : "");
  if (hint) strcat(text, "F1 or Esc: settings");
  pthread_mutex_lock(&lock);
  int width = text_width(text, 0) + 24;
  if (width > FPS_WIDTH) width = FPS_WIDTH;
  fill(drawn[OVERLAY_FPS].pixels, width, 0, 0, width, FPS_HEIGHT, BACK);
  put_text(drawn[OVERLAY_FPS].pixels, width, FPS_HEIGHT, 12, 4, text, 0, TEXT);
  drawn[OVERLAY_FPS].width = width, drawn[OVERLAY_FPS].height = FPS_HEIGHT, drawn[OVERLAY_FPS].version++;
  pthread_mutex_unlock(&lock);
}

int overlay_take(int which, uint32_t *pixels, unsigned *version, int *width, int *height) {
  if (!port_on()) return 0;
  if (which == OVERLAY_MENU ? !overlay_open() : overlay_open() || !(port_value(PORT_SHOW_FPS) || hinting)) return 0;
  pthread_mutex_lock(&lock);
  if (drawn[which].version && drawn[which].version != *version) memcpy(pixels, drawn[which].pixels, (size_t)drawn[which].width * (size_t)drawn[which].height * 4);
  *version = drawn[which].version, *width = drawn[which].width, *height = drawn[which].height;
  pthread_mutex_unlock(&lock);
  return *version != 0;
}
