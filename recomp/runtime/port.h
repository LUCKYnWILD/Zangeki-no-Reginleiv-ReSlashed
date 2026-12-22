// The Zangeki no Reginleiv port's own settings: settings.ini in the port's folder, which
// the menu in the game (overlay.c) changes and writes back. Each is a choice from a short
// list. Most take effect at once; the rest say they need the game started again.
//
// Without a port folder (wii-recomp run by hand on an image) everything here is at its
// default for that: nothing forced, no menu.
#pragma once

typedef enum {
  PORT_RESOLUTION, PORT_SMOOTHING, PORT_TEXTURE_FILTER, PORT_FULLSCREEN, PORT_SHOW_FPS,
  PORT_CAMERA_SPEED, PORT_STICK_DEADZONE, PORT_STICK_CURVE, PORT_INVERT_Y, PORT_GYRO, PORT_GYRO_SPEED, PORT_RUMBLE,
  PORT_WII_POINTER_SPEED, PORT_WII_POINTER_STEADY, PORT_SENSOR_BAR, PORT_REMOTE_SPEAKER,
  PORT_MOUSE_SPEED, PORT_CONTROLS, PORT_DIAGNOSTICS, PORT_SETTINGS,
} PortSetting;

typedef struct {
  const char *key, *label, *help;
  int needs_restart, count, standard;
  struct { const char *name, *label; int value; } choices[8];
} PortChoices;

extern const PortChoices port_settings[PORT_SETTINGS];

int port_on(void);  // Running from a port folder.
// Goes to the folder, reads settings.ini (writing it if it isn't there) and sets the
// console up by it. Returns the game image to run, or stops with why not.
const char *port_start(const char *folder);
int port_value(PortSetting setting);     // Its choice's value.
int port_choice(PortSetting setting);    // Which choice.
int port_changed(PortSetting setting);   // Differs from what the game was started with.
void port_choose(PortSetting setting, int choice);  // And writes settings.ini.
