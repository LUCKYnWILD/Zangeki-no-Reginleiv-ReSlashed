// The game's cursor as a gamepad's right stick and gyro move it (aim.c).
#pragma once
// From the gamepad, at each reading: the stick with its dead zone and response done, y up, and
// how fast the gyro turns, in degrees a second to the right and up. `on` while it's a gamepad
// that plays, as the cursor is otherwise left to the game.
// `swing` is the stick as it is while an attack button is held, else 0.
void aim_set(int on, const float stick[2], const float turning[2], const float *swing);
// The mouse: how far it moved, as parts of the window's width, and whether its slash button is held.
void aim_mouse(float dx, float dy);
void aim_mouse_slash(int held);
void aim_cursor(void);  // Called by the game's own code, once a step.
