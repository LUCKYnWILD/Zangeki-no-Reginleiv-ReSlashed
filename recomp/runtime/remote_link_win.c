// Real Wii Remotes on Windows (remote_link.h), through Windows' HID: a Mayflash DolphinBar
// (W010) in its mode 4, or a remote Windows itself has paired over Bluetooth.
//
// The DolphinBar is a USB adapter with its own Bluetooth radio. In mode 4 it shows Windows
// four HID devices, each with a Wii Remote's own IDs (057e:0306), and passes reports
// through untouched: pointer, motion, MotionPlus, Nunchuk, rumble and speaker. All four are
// there whether or not a remote is, and reading an empty one just waits. Only a write
// tells: with no remote there it fails. So each device is asked for a remote's status, and
// one that takes the question and answers it is a remote. Dolphin's IOWin.cpp describes
// this behavior, and Windows' own habit of keeping devices for remotes that have left.
//
// Each remote has two threads. One reads. The other writes, as a write waits for the
// adapter's next USB turn, which would hold up the game if its own thread did it.
#include <windows.h>
#include <cfgmgr32.h>
#include <hidsdi.h>
#include <hidpi.h>
#undef interface
#include <pthread.h>
#include <stdatomic.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>

#include "remote_link.h"

enum {
  MOST = 4, KNOWN_MOST = 16, PATH_CHARS = 512, INPUT_BYTES = 22, QUEUE = 64, QUEUE_FOR_SPEAKER = 6,
  NINTENDO = 0x057e, REMOTE = 0x0306, REMOTE_PLUS = 0x0330,
  DRAGONRISE = 0x0079, DOLPHINBAR_OTHER_MODE = 0x1803,
  OUTPUT_FIRST = 0x10, OUTPUT_RUMBLE = 0x10, OUTPUT_STATUS = 0x15, OUTPUT_SPEAKER = 0x18, OUTPUT_LAST = 0x1a,
  REPORT_STATUS = 0x20,
  LOOK_EVERY_MS = 1000, LIST_EVERY_LOOKS = 3, ANSWER_MS = 500, WRITE_MS = 1000, WRITE_TRIES = 3, RETRY_MS = 20,
  QUIET_MS = 2000, UNANSWERED_MOST = 3,
};

typedef struct { uint8_t size, data[LINK_REPORT_BYTES]; } Outgoing;

typedef struct {
  int open;
  wchar_t path[PATH_CHARS];
  HANDLE file, stop, work, read_done, write_done;
  int id;
  pthread_t reader, writer;
  _Atomic int lost;      // Told to the core, once.
  _Atomic int stopping;
  _Atomic int rumbling;  // Every report to a remote carries whether it rumbles.
  _Atomic int asked;     // Status questions of our own the remote still owes answers to,
  ULONGLONG asked_at;    // and when the last was asked, by the reader's clock.
  pthread_mutex_t queue_lock;
  Outgoing queue[QUEUE];
  unsigned queue_head, queue_tail, speaker_waiting;
} Device;

static Device devices[MOST];
static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;
static HANDLE look_now;

// Windows gives every report at the size of the longest, filled out with zeros. The game's
// Wii Remote code goes by a report's own size, so it gets that: the ID and what follows.
uint32_t link_win_report_bytes(uint8_t id) {
  switch (id) {
    case 0x20: return 7;
    case 0x21: return 22;
    case 0x22: return 5;
    case 0x30: return 3;
    case 0x31: return 6;
    case 0x32: return 11;
    case 0x33: return 18;
    case 0x34: case 0x35: case 0x36: case 0x37: case 0x3d: case 0x3e: case 0x3f: return 22;
    default: return 0;
  }
}

int link_win_is_remote(int vendor, int product) {
  return vendor == NINTENDO && (product == REMOTE || product == REMOTE_PLUS);
}

// --- Writing ---

// 1 when the remote took it. An empty DolphinBar place fails at once.
static int write_once(HANDLE file, HANDLE done, const uint8_t *report, DWORD bytes) {
  OVERLAPPED io = {.hEvent = done};
  DWORD written = 0;
  ResetEvent(done);
  if (WriteFile(file, report, bytes, &written, &io)) return 1;
  if (GetLastError() != ERROR_IO_PENDING) return 0;
  if (WaitForSingleObject(done, WRITE_MS) != WAIT_OBJECT_0) CancelIoEx(file, &io);
  return GetOverlappedResult(file, &io, &written, TRUE) != 0;  // Waits out a cancel: `io` is on this stack.
}

static void enqueue(Device *device, const uint8_t *report, uint32_t bytes) {
  pthread_mutex_lock(&device->queue_lock);
  unsigned used = device->queue_head - device->queue_tail;
  int speaker = report[0] == OUTPUT_SPEAKER;
  // Speaker sound comes 150 times a second or more. Late, it's no use, so it gives way
  // rather than hold back a rumble or a question the game waits on.
  if (used < QUEUE && !(speaker && device->speaker_waiting >= QUEUE_FOR_SPEAKER)) {
    Outgoing *to = &device->queue[device->queue_head++ % QUEUE];
    to->size = (uint8_t)bytes;
    memcpy(to->data, report, bytes);
    device->speaker_waiting += (unsigned)speaker;
  }
  pthread_mutex_unlock(&device->queue_lock);
  SetEvent(device->work);
}

// The core never hears of a loss from here: say_lost does that, once, from our threads.
static int device_write(void *handle, const uint8_t *report, uint32_t bytes) {
  Device *device = handle;
  if (!bytes || bytes > LINK_REPORT_BYTES) return (int)bytes;
  if (report[0] >= OUTPUT_FIRST && report[0] <= OUTPUT_LAST && bytes > 1) atomic_store(&device->rumbling, report[1] & 1);
  enqueue(device, report, bytes);
  return (int)bytes;
}

static void say_lost(Device *device) {
  if (atomic_load(&device->stopping) || atomic_exchange(&device->lost, 1)) return;
  fprintf(stderr, "remotes: a remote has left\n");
  link_lost(device->id);
}

static void *write_reports(void *handle) {
  Device *device = handle;
  HANDLE waiting[2] = {device->stop, device->work};
  while (WaitForMultipleObjects(2, waiting, FALSE, INFINITE) == WAIT_OBJECT_0 + 1) {
    for (;;) {
      pthread_mutex_lock(&device->queue_lock);
      int some = device->queue_head != device->queue_tail;
      Outgoing next = {0};
      if (some) {
        next = device->queue[device->queue_tail++ % QUEUE];
        if (next.data[0] == OUTPUT_SPEAKER) device->speaker_waiting--;
      }
      pthread_mutex_unlock(&device->queue_lock);
      if (!some || atomic_load(&device->stopping)) break;
      int taken = 0;
      for (int attempt = 0; attempt < WRITE_TRIES && !taken; attempt++) {
        if (attempt) Sleep(RETRY_MS);
        taken = write_once(device->file, device->write_done, next.data, next.size);
      }
      if (!taken) {
        say_lost(device);
        return 0;
      }
    }
  }
  return 0;
}

// --- Reading ---

static void take_report(Device *device, const uint8_t *report, DWORD bytes) {
  uint32_t size = link_win_report_bytes(report[0]);
  if (!size || bytes < size) return;
  if (report[0] == REPORT_STATUS) {
    // The answer to our own question, which the game never asked and shouldn't see.
    int owed = atomic_exchange(&device->asked, 0);
    if (owed > 0 && GetTickCount64() - device->asked_at < ANSWER_MS) return;
  }
  link_input(device->id, report, size);
}

static void *read_reports(void *handle) {
  Device *device = handle;
  uint8_t report[INPUT_BYTES];
  OVERLAPPED io;
  HANDLE waiting[2] = {device->stop, device->read_done};
  SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_ABOVE_NORMAL);
  for (;;) {
    DWORD bytes = 0;
    memset(&io, 0, sizeof io);
    io.hEvent = device->read_done;
    ResetEvent(device->read_done);
    if (!ReadFile(device->file, report, sizeof report, 0, &io) && GetLastError() != ERROR_IO_PENDING) break;
    int stopped = 0, gone = 0;
    for (;;) {
      DWORD woke = WaitForMultipleObjects(2, waiting, FALSE, QUIET_MS);
      if (woke == WAIT_OBJECT_0 + 1) break;
      if (woke != WAIT_TIMEOUT) { stopped = 1; break; }
      // Quiet. A remote lying still may have nothing to say, and one that left the
      // DolphinBar says nothing either. Asking tells them apart.
      if (atomic_fetch_add(&device->asked, 1) >= UNANSWERED_MOST) { gone = 1; break; }
      device->asked_at = GetTickCount64();
      const uint8_t question[2] = {OUTPUT_STATUS, (uint8_t)atomic_load(&device->rumbling)};
      enqueue(device, question, sizeof question);
    }
    if (stopped || gone) {
      CancelIoEx(device->file, &io);
      GetOverlappedResult(device->file, &io, &bytes, TRUE);
      if (stopped) return 0;
      break;
    }
    if (!GetOverlappedResult(device->file, &io, &bytes, FALSE)) break;
    if (bytes) take_report(device, report, bytes);
  }
  say_lost(device);
  return 0;
}

// --- Taking up a device, and letting it go ---

static void close_handles(Device *device) {
  HANDLE *all[] = {&device->file, &device->stop, &device->work, &device->read_done, &device->write_done};
  for (size_t i = 0; i < sizeof all / sizeof *all; i++) {
    if (*all[i] && *all[i] != INVALID_HANDLE_VALUE) CloseHandle(*all[i]);
    *all[i] = 0;
  }
}

// The game hung up: neither the DolphinBar nor Windows can turn a remote off, so it
// sleeps until a press. Otherwise the core is done with it, and its place is free again.
static int device_close(void *handle, int power_off) {
  Device *device = handle;
  if (power_off) return 0;
  atomic_store(&device->stopping, 1);
  SetEvent(device->stop);
  pthread_join(device->reader, 0);
  pthread_join(device->writer, 0);
  pthread_mutex_lock(&lock);
  close_handles(device);
  device->open = 0;
  pthread_mutex_unlock(&lock);
  return 1;
}

static const LinkOps ops = {device_write, device_close};

// Asks for a remote's status and waits for it. What else arrives first is let go, as
// nothing has been told of this remote yet.
static int answers(Device *device) {
  const uint8_t question[2] = {OUTPUT_STATUS, 0};
  if (!write_once(device->file, device->write_done, question, sizeof question)) return 0;
  ULONGLONG until = GetTickCount64() + ANSWER_MS;
  for (;;) {
    uint8_t report[INPUT_BYTES] = {0};
    OVERLAPPED io = {.hEvent = device->read_done};
    DWORD bytes = 0;
    ULONGLONG now = GetTickCount64();
    if (now >= until) return 0;
    ResetEvent(device->read_done);
    if (!ReadFile(device->file, report, sizeof report, 0, &io)) {
      if (GetLastError() != ERROR_IO_PENDING) return 0;
      if (WaitForSingleObject(device->read_done, (DWORD)(until - now)) != WAIT_OBJECT_0) CancelIoEx(device->file, &io);
    }
    if (!GetOverlappedResult(device->file, &io, &bytes, TRUE)) return 0;
    if (bytes >= 7 && report[0] == REPORT_STATUS) {
      fprintf(stderr, "remotes: found a remote, battery %d%%\n", report[6] * 100 / 255);
      return 1;
    }
  }
}

// An address for a device that tells us none. Its first byte marks it as made up, so the
// core doesn't keep a player number for it: a DolphinBar gives its places out in the
// order remotes connect, so a place isn't any one remote.
static void made_up_address(const wchar_t *path, uint8_t address[6]) {
  uint64_t hash = 0xcbf29ce484222325ull;
  for (; *path; path++) hash = (hash ^ (uint64_t)towlower(*path)) * 0x100000001b3ull;
  address[0] = LINK_ADDRESS_MADE_UP;
  for (int i = 1; i < 6; i++) address[i] = (uint8_t)(hash >> (i * 8));
}

// Takes up the device at a path if a remote answers there: its id, or -1. Tests give the
// path of a named pipe, which reads and writes as a HID device does.
int link_win_adopt(const wchar_t *path) {
  Device *device = 0;
  pthread_mutex_lock(&lock);
  for (int i = 0; i < MOST; i++) {
    if (devices[i].open && !_wcsicmp(devices[i].path, path)) { pthread_mutex_unlock(&lock); return -1; }
    if (!devices[i].open && !device) device = &devices[i];
  }
  if (device) {
    memset(device, 0, sizeof *device);
    pthread_mutex_init(&device->queue_lock, 0);
    device->open = 1;
    device->id = -1;
    wcsncpy(device->path, path, PATH_CHARS - 1);
  }
  pthread_mutex_unlock(&lock);
  if (!device) return -1;
  device->file = CreateFileW(path, GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, 0, OPEN_EXISTING, FILE_FLAG_OVERLAPPED, 0);
  device->stop = CreateEventW(0, TRUE, FALSE, 0);
  device->work = CreateEventW(0, FALSE, FALSE, 0);
  device->read_done = CreateEventW(0, TRUE, FALSE, 0);
  device->write_done = CreateEventW(0, TRUE, FALSE, 0);
  if (device->file != INVALID_HANDLE_VALUE && answers(device)) {
    uint8_t address[6];
    made_up_address(path, address);
    // With no name the core asks whether it's a Balance Board. What it asks waits in the
    // queue, and the answers wait in Windows, until the threads start with the id known.
    device->id = link_attach(address, 0, &ops, device);
  }
  if (device->id < 0) {
    pthread_mutex_lock(&lock);
    close_handles(device);
    device->open = 0;
    pthread_mutex_unlock(&lock);
    return -1;
  }
  pthread_create(&device->writer, 0, write_reports, device);
  pthread_create(&device->reader, 0, read_reports, device);
  return device->id;
}

// --- Looking for devices ---

// The IDs of the device at a path, opened with no access, so nothing it's doing is disturbed.
static int device_ids(const wchar_t *path, int *vendor, int *product) {
  HANDLE file = CreateFileW(path, 0, FILE_SHARE_READ | FILE_SHARE_WRITE, 0, OPEN_EXISTING, 0, 0);
  if (file == INVALID_HANDLE_VALUE) return 0;
  HIDD_ATTRIBUTES about = {.Size = sizeof about};
  int known = HidD_GetAttributes(file, &about);
  CloseHandle(file);
  *vendor = about.VendorID, *product = about.ProductID;
  return known;
}

// Every HID device that could be a remote. Returns how many.
static int list_remotes(wchar_t (*paths)[PATH_CHARS], int most) {
  GUID hid;
  ULONG chars = 0;
  int count = 0, other_mode = 0;
  static int told;
  HidD_GetHidGuid(&hid);
  if (CM_Get_Device_Interface_List_SizeW(&chars, &hid, 0, CM_GET_DEVICE_INTERFACE_LIST_PRESENT) != CR_SUCCESS || chars < 2) return 0;
  wchar_t *list = calloc(chars, sizeof *list);
  if (list && CM_Get_Device_Interface_ListW(&hid, 0, list, chars, CM_GET_DEVICE_INTERFACE_LIST_PRESENT) == CR_SUCCESS) {
    for (wchar_t *path = list; *path; path += wcslen(path) + 1) {
      int vendor, product;
      if (wcslen(path) >= PATH_CHARS || !device_ids(path, &vendor, &product)) continue;
      if (link_win_is_remote(vendor, product) && count < most) wcscpy(paths[count++], path);
      other_mode |= vendor == DRAGONRISE && product == DOLPHINBAR_OTHER_MODE;
    }
  }
  free(list);
  if (other_mode && !count && !told) {
    told = 1;
    fprintf(stderr, "remotes: a DolphinBar is plugged in, but not in mode 4: press its MODE button until the light by 4 is lit\n");
  }
  if (count) told = 0;
  return count;
}

static void *look(void *unused) {
  (void)unused;
  static wchar_t paths[KNOWN_MOST][PATH_CHARS];
  int count = 0, was = -1;
  for (unsigned looks = 0;; looks++) {
    if (looks % LIST_EVERY_LOOKS == 0) count = list_remotes(paths, KNOWN_MOST);
    if (count != was) {
      if (count) fprintf(stderr, "remotes: %d place%s for a Wii Remote (a DolphinBar in mode 4 has four): press a button on the remote\n", count, count == 1 ? "" : "s");
      was = count;
    }
    for (int i = 0; i < count; i++) link_win_adopt(paths[i]);
    WaitForSingleObject(look_now, LOOK_EVERY_MS);
  }
  return 0;
}

void link_backend_start(int mode) {
  (void)mode;
  look_now = CreateEventW(0, FALSE, FALSE, 0);
  pthread_t thread;
  pthread_create(&thread, 0, look, 0);
  pthread_detach(thread);
}

void link_backend_search(void) {
  if (look_now) SetEvent(look_now);
}

void link_backend_handover(void) {}

// The console is about to end: a remote left rumbling would carry on by itself.
void link_win_quiet(void) {
  pthread_mutex_lock(&lock);
  for (int i = 0; i < MOST; i++) {
    Device *device = &devices[i];
    if (!device->open || device->id < 0 || atomic_load(&device->lost) || !atomic_load(&device->rumbling)) continue;
    HANDLE done = CreateEventW(0, TRUE, FALSE, 0);
    const uint8_t still[2] = {OUTPUT_RUMBLE, 0};
    write_once(device->file, done, still, sizeof still);
    CloseHandle(done);
  }
  pthread_mutex_unlock(&lock);
}
