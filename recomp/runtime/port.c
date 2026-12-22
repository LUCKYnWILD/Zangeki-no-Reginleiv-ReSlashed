// The port's settings (port.h).
#include <dirent.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "port.h"

#define ON_OFF {"off", "Off", 0}, {"on", "On", 1}
const PortChoices port_settings[PORT_SETTINGS] = {
  [PORT_RESOLUTION] = {"resolution", "Resolution", "How finely the game is drawn. 4K is six times the Wii's detail each way.", 1, 5, 4,
    {{"480p", "480p (Wii)", 1}, {"720p", "720p", 2}, {"1080p", "1080p", 3}, {"1440p", "1440p", 4}, {"4k", "4K", 6}}},
  [PORT_SMOOTHING] = {"smoothing", "Edge smoothing", "Draws larger than the resolution and shrinks it, which smooths jagged edges. Heavy on the graphics card.", 1, 3, 1,
    {{"off", "Off", 2}, {"1.5x", "1.5x", 3}, {"2x", "2x", 4}}},
  [PORT_TEXTURE_FILTER] = {"texture_filter", "Texture sharpness", "Keeps ground and walls sharp when seen at a slope (anisotropic filtering).", 0, 5, 4,
    {{"off", "As on the Wii", 0}, {"2x", "2x", 1}, {"4x", "4x", 2}, {"8x", "8x", 3}, {"16x", "16x", 4}}},
  [PORT_FULLSCREEN] = {"fullscreen", "Full screen", "Alt+Enter or F11 switches too.", 0, 2, 1, {{"no", "Off", 0}, {"yes", "On", 1}}},
  [PORT_SHOW_FPS] = {"show_fps", "Frame rate counter", "Shows the game's frame rate in the corner.", 0, 2, 0, {ON_OFF}},
  [PORT_CAMERA_SPEED] = {"aim_speed", "Aim speed", "How fast the right stick moves the cursor. At 100%, full tilt crosses the screen in a second.", 0, 8, 3,
    {{"40", "40%", 40}, {"60", "60%", 60}, {"80", "80%", 80}, {"100", "100%", 100}, {"130", "130%", 130}, {"160", "160%", 160}, {"200", "200%", 200}, {"300", "300%", 300}}},
  [PORT_STICK_DEADZONE] = {"stick_deadzone", "Stick dead zone", "How far a stick moves before it counts. Raise it if the cursor drifts.", 0, 6, 2,
    {{"0", "None", 0}, {"5", "5%", 5}, {"10", "10%", 10}, {"15", "15%", 15}, {"20", "20%", 20}, {"30", "30%", 30}}},
  [PORT_STICK_CURVE] = {"stick_curve", "Aim response", "Fine makes small stick moves gentler, for careful aiming. Full tilt stays as fast.", 0, 3, 1,
    {{"linear", "Even", 100}, {"fine", "Fine", 150}, {"finest", "Finest", 200}}},
  [PORT_INVERT_Y] = {"invert_y", "Invert aiming up/down", "On top of the game's own setting.", 0, 2, 0, {ON_OFF}},
  [PORT_GYRO] = {"gyro", "Gyro aiming", "Turning a PlayStation or Switch controller moves the cursor. Xbox controllers have no gyro.", 0, 3, 0,
    {{"off", "Off", 0}, {"aiming", "While L2/ZL is held", 1}, {"always", "Always", 2}}},
  [PORT_GYRO_SPEED] = {"gyro_speed", "Gyro speed", "How far the cursor moves as the controller turns.", 0, 6, 2,
    {{"50", "50%", 50}, {"75", "75%", 75}, {"100", "100%", 100}, {"150", "150%", 150}, {"200", "200%", 200}, {"300", "300%", 300}}},
  [PORT_RUMBLE] = {"rumble", "Rumble", "The controller's vibration.", 0, 2, 1, {ON_OFF}},
  [PORT_WII_POINTER_SPEED] = {"wii_pointer_speed", "Pointer speed", "How far the pointer moves as the Wii Remote does.", 0, 7, 2,
    {{"60", "60%", 60}, {"80", "80%", 80}, {"100", "100%", 100}, {"120", "120%", 120}, {"140", "140%", 140}, {"160", "160%", 160}, {"200", "200%", 200}}},
  [PORT_WII_POINTER_STEADY] = {"wii_pointer_steady", "Pointer steadying", "Evens out a shaky hand. More steadying follows quick moves a little later.", 0, 4, 0,
    {{"off", "Off", 0}, {"low", "Low", 35}, {"medium", "Medium", 60}, {"high", "High", 78}}},
  [PORT_SENSOR_BAR] = {"sensor_bar", "DolphinBar position", "Where the bar sits.", 1, 2, 0, {{"below", "Below the screen", 0}, {"above", "Above the screen", 1}}},
  [PORT_REMOTE_SPEAKER] = {"remote_speaker", "Remote's speaker", "Sound from the Wii Remote itself.", 1, 2, 1, {ON_OFF}},
  [PORT_MOUSE_SPEED] = {"mouse_speed", "Mouse speed", "How far the cursor moves with the mouse. At 100%, across the window moves it across the screen.", 0, 7, 3,
    {{"40", "40%", 40}, {"60", "60%", 60}, {"80", "80%", 80}, {"100", "100%", 100}, {"130", "130%", 130}, {"160", "160%", 160}, {"200", "200%", 200}}},
  [PORT_CONTROLS] = {"controls", "Controls", "Automatic uses a Wii Remote if one is there, else a gamepad and the keyboard and mouse together.", 1, 4, 0,
    {{"auto", "Automatic", 0}, {"wiimote", "Wii Remote", 1}, {"gamepad", "Gamepad", 2}, {"keyboard", "Keyboard and mouse", 3}}},
  [PORT_DIAGNOSTICS] = {"diagnostics", "Problem finding", "Writes extra detail to log.txt. Only needed when something goes wrong.", 1, 2, 0, {ON_OFF}},
};

static _Atomic int chosen[PORT_SETTINGS];
static int started_with[PORT_SETTINGS], on;

int port_on(void) { return on; }
int port_choice(PortSetting setting) { return atomic_load_explicit(&chosen[setting], memory_order_relaxed); }
int port_value(PortSetting setting) {
  const PortChoices *s = &port_settings[setting];
  return s->choices[on ? port_choice(setting) : s->standard].value;
}
int port_changed(PortSetting setting) { return on && port_choice(setting) != started_with[setting]; }

static const char *const introduction =
  "# Zangeki no Reginleiv settings. Press F1 or Esc in the game, or View and Menu of a\n"
  "# gamepad together, to change them there. You can edit them here too, while the game is closed.\n";

static void write_settings(void) {
  FILE *file = fopen("settings.ini.new", "w");
  if (!file) { fprintf(stderr, "settings: couldn't write settings.ini\n"); return; }
  fputs(introduction, file);
  for (int s = 0; s < PORT_SETTINGS; s++) {
    const PortChoices *setting = &port_settings[s];
    fprintf(file, "\n# %s. %s\n# One of:", setting->label, setting->help);
    for (int c = 0; c < setting->count; c++) fprintf(file, "%s %s", c ? "," : "", setting->choices[c].name);
    fprintf(file, "\n%s=%s\n", setting->key, setting->choices[port_choice((PortSetting)s)].name);
  }
  int failed = ferror(file);
  if (fclose(file) || failed || rename("settings.ini.new", "settings.ini")) fprintf(stderr, "settings: couldn't write settings.ini\n");
}

// A line it can't use is said in the log and left at the usual choice: a mistyped setting
// shouldn't keep the game from starting.
static void read_settings(void) {
  for (int s = 0; s < PORT_SETTINGS; s++) atomic_store(&chosen[s], port_settings[s].standard);
  FILE *file = fopen("settings.ini", "r");
  char line[256];
  while (file && fgets(line, sizeof line, file)) {
    char *key = line + strspn(line, " \t"), *equals = strchr(key, '=');
    if (*key == '#' || *key == '\r' || *key == '\n' || !*key || !equals) continue;
    *equals = 0;
    char *value = equals + 1 + strspn(equals + 1, " \t");
    key[strcspn(key, " \t")] = 0;
    value[strcspn(value, " \t\r\n#")] = 0;
    int s = 0, c = 0;
    while (s < PORT_SETTINGS && strcmp(key, port_settings[s].key)) s++;
    if (s == PORT_SETTINGS) { fprintf(stderr, "settings: there's no setting called %s\n", key); continue; }
    while (c < port_settings[s].count && strcasecmp(value, port_settings[s].choices[c].name)) c++;
    if (c < port_settings[s].count) atomic_store(&chosen[s], c);
    else fprintf(stderr, "settings: %s can't be %s, so it's %s\n", key, value, port_settings[s].choices[port_settings[s].standard].name);
  }
  if (file) fclose(file);
  write_settings();
}

void port_choose(PortSetting setting, int choice) {
  if (choice < 0 || choice >= port_settings[setting].count || choice == port_choice(setting)) return;
  atomic_store(&chosen[setting], choice);
  write_settings();
}

static const char *controls_text(void) {
  switch (port_value(PORT_CONTROLS)) {
    case 1: return "[remotes]\nmode = auto\n[player1]\nsource = keyboard, mouse\nattachment = nunchuk\npointer = mouse\n[board]\nsource = none\n";
    case 2: return "[remotes]\nmode = simulated\n[player1]\nsource = keyboard, pad\nattachment = classic\n[board]\nsource = none\n";
    case 3: return "[remotes]\nmode = simulated\n[player1]\nsource = keyboard, mouse\nattachment = classic\n[board]\nsource = none\n";
  }
  return "[remotes]\nmode = auto\n[player1]\nsource = keyboard, mouse, pad\nattachment = classic\npad_attachment = classic\n[board]\nsource = none\n";
}

static void port_stop(const char *why) {
  fprintf(stderr, "stop: %s\n", why);
  exit(1);
}

const char *port_start(const char *folder) {
  if (chdir(folder)) port_stop("the game's folder isn't there");
  // Everything said goes to log.txt, as there's no console window to say it in.
  if (!getenv("WII_RECOMP_LOG_HERE")) {
    if (!freopen("log.txt", "w", stderr)) port_stop("log.txt couldn't be written: the game's folder must be one you can write to");
    setvbuf(stderr, 0, _IONBF, 0);
  }
  static char game[512];
  DIR *games = opendir("game");
  struct dirent *entry;
  while (games && (entry = readdir(games))) {
    size_t length = strlen(entry->d_name);
    if (length > 4 && !strcmp(entry->d_name + length - 4, ".wrd")) snprintf(game, sizeof game, "game/%.400s", entry->d_name);
  }
  if (games) closedir(games);
  if (!game[0]) port_stop("there's no game in the game folder. Run Build Reginleiv.bat again");
  on = 1;
  read_settings();
  for (int s = 0; s < PORT_SETTINGS; s++) started_with[s] = port_choice((PortSetting)s);
  char scale[16];
  snprintf(scale, sizeof scale, "%d/2", port_value(PORT_RESOLUTION) * port_value(PORT_SMOOTHING));
  setenv("WII_RECOMP_SCALE", scale, 0);
  setenv("WII_RECOMP_FULLSCREEN", port_value(PORT_FULLSCREEN) ? "1" : "0", 0);
  setenv("WII_RECOMP_SENSOR_BAR", port_value(PORT_SENSOR_BAR) ? "above" : "below", 0);
  if (!port_value(PORT_REMOTE_SPEAKER)) setenv("WII_RECOMP_SPEAKER", "off", 0);
  setenv("WII_RECOMP_WINDOW_TITLE", "Zangeki no Reginleiv", 0);
  setenv("WII_RECOMP_FPS_LOG", "1", 0);
  setenv("WII_RECOMP_CONTROLLERS_TEXT", controls_text(), 0);
  if (port_value(PORT_DIAGNOSTICS)) {
    setenv("WII_RECOMP_DISC_LOG", "1", 0);
    setenv("WII_RECOMP_FRAME_LOG", "2", 0);
    setenv("WII_RECOMP_CRASH_DUMP", "crash-memory.bin", 0);
  }
  static const char *const kept[][2] = {
    {"WII_RECOMP_SAVES", "saves"}, {"WII_RECOMP_SHADER_CACHE", "app/shader-cache"}, {"WII_RECOMP_TITLE_DATA", "app/title-data"},
    {"WII_RECOMP_CACHE", "app/native-cache"}, {"WII_RECOMP_GAPS", "app/gaps.txt"}, {"WII_RECOMP_REMOTE_SLOTS", "app/remotes.txt"}};
  for (size_t i = 0; i < sizeof kept / sizeof *kept; i++) setenv(kept[i][0], kept[i][1], 0);
  return game;
}
