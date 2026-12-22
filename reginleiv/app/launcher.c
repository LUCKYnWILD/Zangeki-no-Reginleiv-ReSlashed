// "Zangeki no Reginleiv.exe": starts the game's program, app\wii-recomp.exe, in the folder
// this is in, with no console window, and says why if it ends with an error.
#define WIN32_LEAN_AND_MEAN
#include <stdio.h>
#include <string.h>
#include <windows.h>

static const char NAME[] = "Zangeki no Reginleiv";

static void say(const char *text) { MessageBoxA(0, text, NAME, MB_OK | MB_ICONERROR | MB_SETFOREGROUND); }

// The last line of log.txt that says why the game stopped.
static int reason(char *to, size_t bytes) {
  FILE *log = fopen("log.txt", "rb");
  char line[1000];
  int found = 0;
  if (!log) return 0;
  while (fgets(line, sizeof line, log)) {
    const char *why = !strncmp(line, "stop: ", 6) ? line + 6 : !strncmp(line, "game panic: ", 12) ? line : 0;
    if (why) snprintf(to, bytes, "The game stopped: %s", why), found = 1;
  }
  fclose(log);
  return found;
}

int WINAPI WinMain(HINSTANCE instance, HINSTANCE before, LPSTR arguments, int show) {
  (void)instance, (void)before, (void)arguments, (void)show;
  WCHAR here[4096];
  DWORD length = GetModuleFileNameW(0, here, 4096);
  while (length && here[length - 1] != L'\\') length--;
  here[length] = 0;
  if (!SetCurrentDirectoryW(here)) { say("The game's folder couldn't be opened."); return 1; }
  if (GetFileAttributesW(L"app\\wii-recomp.exe") == INVALID_FILE_ATTRIBUTES) {
    say("The app folder is missing. Keep this program in the folder it was built in, with its app and game folders.");
    return 1;
  }
  WCHAR command[] = L"app\\wii-recomp.exe --port .";
  STARTUPINFOW start = {.cb = sizeof start};
  PROCESS_INFORMATION game;
  if (!CreateProcessW(L"app\\wii-recomp.exe", command, 0, 0, FALSE, CREATE_NO_WINDOW, 0, 0, &start, &game)) {
    say("Windows couldn't start app\\wii-recomp.exe. Security software may have blocked it.");
    return 1;
  }
  AllowSetForegroundWindow(game.dwProcessId);
  WaitForSingleObject(game.hProcess, INFINITE);
  DWORD code = 0;
  GetExitCodeProcess(game.hProcess, &code);
  if (!code) return 0;
  char text[1200];
  if (!reason(text, sizeof text - 80)) snprintf(text, sizeof text, "The game closed unexpectedly (code %08lx).", code);
  strcat(text, "\n\nlog.txt in the game's folder says more.");
  say(text);
  return (int)code;
}
