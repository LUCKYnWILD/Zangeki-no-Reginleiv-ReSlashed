// The Windows backend (remote_link_win.c) with a made-up DolphinBar: named pipes stand in
// for its HID devices, as they're read and written the same way. Runs on Windows, or under
// Wine. Compiled with remote_link.c and remote_link_win.c.
#include <windows.h>
#undef interface
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "remote_link.h"

int link_win_adopt(const wchar_t *path);
uint32_t link_win_report_bytes(uint8_t id);
int link_win_is_remote(int vendor, int product);
void link_loopback_start(void) {}
uint64_t time_base(void) { return GetTickCount64() * 60750ull; }

static int failures;
#define CHECK(what) do { if (!(what)) { printf("line %d: %s\n", __LINE__, #what); failures++; } } while (0)

typedef struct {
  const wchar_t *path;
  HANDLE pipe;
  volatile LONG here;         // A remote is linked to this place.
  volatile LONG statuses, rumble_on, rumble_off, speaker, others;
  volatile LONG answer;       // It answers questions.
} Place;

static void put(Place *place, const uint8_t *data, DWORD bytes) {
  uint8_t report[22] = {0};  // Always the longest report's size, as Windows gives them.
  memcpy(report, data, bytes);
  OVERLAPPED io = {.hEvent = CreateEventW(0, TRUE, FALSE, 0)};
  DWORD written;
  if (!WriteFile(place->pipe, report, sizeof report, &written, &io) && GetLastError() == ERROR_IO_PENDING) GetOverlappedResult(place->pipe, &io, &written, TRUE);
  CloseHandle(io.hEvent);
}

static DWORD WINAPI remote(void *handle) {
  Place *place = handle;
  HANDLE event = CreateEventW(0, TRUE, FALSE, 0);
  for (;;) {
    OVERLAPPED io = {.hEvent = event};
    DWORD bytes = 0;
    uint8_t got[64];
    ResetEvent(event);
    if (!ConnectNamedPipe(place->pipe, &io) && GetLastError() == ERROR_IO_PENDING) GetOverlappedResult(place->pipe, &io, &bytes, TRUE);
    for (;;) {
      memset(&io, 0, sizeof io);
      io.hEvent = event;
      ResetEvent(event);
      if (!ReadFile(place->pipe, got, sizeof got, &bytes, &io)) {
        if (GetLastError() != ERROR_IO_PENDING) break;
        if (!GetOverlappedResult(place->pipe, &io, &bytes, TRUE)) break;
      }
      if (!place->here) break;
      if (got[0] == 0x15) {
        InterlockedIncrement(&place->statuses);
        if (got[1] & 1) InterlockedIncrement(&place->others);  // Asked with the rumble kept on.
        if (place->answer) put(place, (uint8_t[]){0x20, 0, 0, 0x02, 0, 0, 0xc0}, 7);
      } else if (got[0] == 0x16 && place->answer) {
        put(place, (uint8_t[]){0x22, 0, 0, 0x16, 7}, 5);  // Nothing in the attachment port.
      } else if (got[0] == 0x10) {
        InterlockedIncrement(got[1] & 1 ? &place->rumble_on : &place->rumble_off);
      } else if (got[0] == 0x18) {
        InterlockedIncrement(&place->speaker);
      }
    }
    DisconnectNamedPipe(place->pipe);
  }
  return 0;
}

static void open_place(Place *place, const wchar_t *path) {
  place->path = path;
  place->pipe = CreateNamedPipeW(path, PIPE_ACCESS_DUPLEX | FILE_FLAG_OVERLAPPED, PIPE_TYPE_MESSAGE | PIPE_READMODE_MESSAGE, 1, 4096, 4096, 0, 0);
  CHECK(place->pipe != INVALID_HANDLE_VALUE);
  CreateThread(0, 0, remote, place, 0, 0);
}

static int wait_for_slot(int slot, int linked, int ms) {
  for (; ms > 0 && link_linked(slot) != linked; ms -= 10) {
    for (int s = 0; s < BLUETOOTH_DEVICES; s++) link_take_lost(s);
    link_update(time_base());
    Sleep(10);
  }
  return link_linked(slot) == linked;
}

static int wait_report(int slot, uint8_t *report, int ms) {
  int bytes = 0;
  for (; ms > 0 && !(bytes = link_poll(slot, report)); ms -= 5) Sleep(5);
  return bytes;
}

int main(void) {
  setvbuf(stdout, 0, _IONBF, 0);
  static Place first, second;
  uint8_t report[LINK_REPORT_BYTES];
  DWORD began;

  CHECK(link_win_is_remote(0x057e, 0x0306) && link_win_is_remote(0x057e, 0x0330) && !link_win_is_remote(0x057e, 0x0337));
  CHECK(link_win_report_bytes(0x37) == 22 && link_win_report_bytes(0x33) == 18 && link_win_report_bytes(0x01) == 0);

  open_place(&first, L"\\\\.\\pipe\\dolphinbar-1");
  open_place(&second, L"\\\\.\\pipe\\dolphinbar-2");
  Sleep(100);

  // An empty place isn't a remote, and one that takes a question but never answers isn't either.
  CHECK(link_win_adopt(first.path) == -1);
  Sleep(100);
  first.here = 1;
  CHECK(link_win_adopt(first.path) == -1);
  Sleep(100);

  // A remote on the second place alone is player 1.
  second.here = second.answer = 1;
  CHECK(link_win_adopt(second.path) >= 0);
  CHECK(link_win_adopt(second.path) == -1);  // Once only.
  CHECK(wait_for_slot(0, 1, 3000));
  CHECK(link_kind(0) == LINK_REMOTE);
  CHECK(link_take_wake(0) == 1);
  CHECK(link_poll(0, report) == 0);  // Nothing of the finding reaches the game.

  // Reports arrive at their own size, in order, MotionPlus and pointer bytes untouched.
  uint8_t motion[22] = {0x37, 0x00, 0x08, 0x81, 0x82, 0x9a};
  for (int i = 6; i < 22; i++) motion[i] = (uint8_t)(i * 11);
  put(&second, motion, 22);
  put(&second, (uint8_t[]){0x30, 0x00, 0x04}, 3);
  CHECK(wait_report(0, report, 1000) == 22 && !memcmp(report, motion, 22));
  CHECK(wait_report(0, report, 1000) == 3 && report[2] == 0x04);

  // 200 reports a second for a second: none lost.
  int got = 0;
  for (int i = 0; i < 200; i++) {
    motion[21] = (uint8_t)i;
    put(&second, motion, 22);
    while (link_poll(0, report)) { CHECK(report[21] == (uint8_t)got); got++; }
    Sleep(5);
  }
  while (wait_report(0, report, 50)) got++;
  CHECK(got == 200);

  // The game's writes don't wait, and a flood of speaker sound doesn't hold back a rumble.
  began = GetTickCount();
  uint8_t sound[22] = {0x18, 0xa0};
  for (int i = 0; i < 300; i++) link_send(0, sound, sizeof sound);
  link_send(0, (uint8_t[]){0x10, 1}, 2);
  CHECK(GetTickCount() - began < 100);
  Sleep(300);
  CHECK(second.rumble_on == 1 && second.speaker >= 1);

  // The game's own question gets its answer.
  link_send(0, (uint8_t[]){0x15, 1}, 2);
  CHECK(wait_report(0, report, 1000) == 7 && report[0] == 0x20);

  // Lying still, the remote is asked if it's there, rumble as it was, and the game isn't told.
  LONG asked = second.statuses, kept = second.others;
  Sleep(2600);
  CHECK(second.statuses == asked + 1 && second.others == kept + 1);
  CHECK(link_poll(0, report) == 0 && link_linked(0));

  // A game hanging up leaves it asleep, and a press wakes it.
  link_guest_disconnected(0);
  CHECK(link_linked(0) && !link_take_wake(0));
  put(&second, (uint8_t[]){0x30, 0x00, 0x08}, 3);
  Sleep(100);
  CHECK(link_take_wake(0) == 1);

  // The end of the console stills it.
  link_win_quiet();
  Sleep(100);
  CHECK(second.rumble_off == 1);

  // A second remote is player 2. The first leaving frees player 1, and it comes back there.
  first.answer = 1;
  CHECK(link_win_adopt(first.path) >= 0);
  CHECK(wait_for_slot(1, 1, 3000));
  second.here = 0;
  link_send(0, (uint8_t[]){0x10, 0}, 2);
  CHECK(wait_for_slot(0, 0, 3000));
  CHECK(link_linked(1));
  CHECK(link_win_adopt(second.path) == -1);
  Sleep(100);
  second.here = 1;
  for (int i = 0; i < 20 && link_win_adopt(second.path) < 0; i++) Sleep(100);
  CHECK(wait_for_slot(0, 1, 3000));

  // One that goes silent without a word is given up on.
  first.answer = 0;
  CHECK(wait_for_slot(1, 0, 12000));

  printf(failures ? "%d failed\n" : "ok\n", failures);
  return failures != 0;
}
