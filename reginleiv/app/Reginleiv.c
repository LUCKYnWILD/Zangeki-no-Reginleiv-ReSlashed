/* Reginleiv.exe: the project's one program. It holds no game data.
 *
 *   Reginleiv.exe                    double-clicked: builds the game the first time (in a window,
 *                                    as "Build Reginleiv.bat" does), then starts it
 *   Reginleiv.exe --prepare --game=<disc image> --data=<folder>
 *                                    RecompLauncher's setup step: builds the game into
 *                                    <folder>\game, asking nothing (reginleiv\setup.py --prepare)
 *   Reginleiv.exe --data=<folder>    RecompLauncher's Play: starts the game in <folder>\game
 *
 * Exit codes: 0 fine, 1 the build failed or Python is missing, 3 the game isn't set up yet,
 * otherwise the game's own.
 */
#define WIN32_LEAN_AND_MEAN
#include <stdio.h>
#include <string.h>
#include <windows.h>

static const char GAME[] = "Zangeki no Reginleiv.exe";
static char here[MAX_PATH];  // This program's folder: the project's.

static int file_exists(const char *path) {
  DWORD kind = GetFileAttributesA(path);
  return kind != INVALID_FILE_ATTRIBUTES && !(kind & FILE_ATTRIBUTE_DIRECTORY);
}

// Runs a command line in a folder. Its output goes where this program's does (RecompLauncher
// reads the setup step's progress lines from it). Returns its exit code if it waits.
static int run(const char *command, const char *folder, int wait, int console) {
  STARTUPINFOA start = {.cb = sizeof start};
  PROCESS_INFORMATION child;
  HANDLE out = GetStdHandle(STD_OUTPUT_HANDLE), err = GetStdHandle(STD_ERROR_HANDLE);
  if (out && out != INVALID_HANDLE_VALUE) {
    start.dwFlags = STARTF_USESTDHANDLES;
    start.hStdInput = GetStdHandle(STD_INPUT_HANDLE), start.hStdOutput = out, start.hStdError = err ? err : out;
  }
  char line[8192];
  snprintf(line, sizeof line, "%s", command);
  if (!CreateProcessA(0, line, 0, 0, TRUE, console ? 0 : CREATE_NO_WINDOW, 0, folder, &start, &child)) return -1;
  DWORD code = 0;
  if (wait) {
    WaitForSingleObject(child.hProcess, INFINITE);
    GetExitCodeProcess(child.hProcess, &code);
  } else {
    AllowSetForegroundWindow(child.dwProcessId);
  }
  CloseHandle(child.hProcess), CloseHandle(child.hThread);
  return (int)code;
}

static const char *find_python(void) {
  if (run("py -3 -c \"import sys; sys.exit(sys.version_info < (3, 9))\"", here, 1, 0) == 0) return "py -3";
  if (run("python -c \"import sys; sys.exit(sys.version_info < (3, 9))\"", here, 1, 0) == 0) return "python";
  return 0;
}

static const char *value(int argc, char **argv, const char *name) {
  size_t length = strlen(name);
  for (int i = 1; i < argc; i++)
    if (!strncmp(argv[i], name, length) && argv[i][length] == '=') return argv[i] + length + 1;
  return 0;
}

static int flag(int argc, char **argv, const char *name) {
  for (int i = 1; i < argc; i++)
    if (!strcmp(argv[i], name)) return 1;
  return 0;
}

int main(int argc, char **argv) {
  GetModuleFileNameA(0, here, sizeof here);
  char *slash = strrchr(here, '\\');
  if (slash) *slash = 0;
  SetCurrentDirectoryA(here);

  const char *data = value(argc, argv, "--data");
  char folder[MAX_PATH], game[MAX_PATH + 64], ok[MAX_PATH + 16], command[8192];
  if (data) snprintf(folder, sizeof folder, "%s\\game", data);
  else snprintf(folder, sizeof folder, "%s\\Zangeki no Reginleiv", here);
  snprintf(game, sizeof game, "%s\\%s", folder, GAME);
  snprintf(ok, sizeof ok, "%s\\build.ok", folder);

  if (flag(argc, argv, "--prepare")) {
    const char *disc = value(argc, argv, "--game"), *python = find_python();
    if (!python) {
      printf("Python 3 wasn't found. Install it from https://www.python.org/downloads/ (tick \"Add python.exe to PATH\"), then set the game up again.\n");
      fflush(stdout);
      return 1;
    }
    snprintf(command, sizeof command, "%s -u \"%s\\reginleiv\\setup.py\" --prepare --data=\"%s\"%s%s%s", python, here, data ? data : here,
             disc ? " --game=\"" : "", disc ? disc : "", disc ? "\"" : "");
    fflush(stdout);
    return run(command, here, 1, 0) == 0 ? 0 : 1;
  }

  if (data) {  // RecompLauncher's Play: the game's own launcher, waited for, so the launcher knows when play ends.
    if (!file_exists(game) || !file_exists(ok)) return 3;
    snprintf(command, sizeof command, "\"%s\"", game);
    return run(command, folder, 1, 0);
  }

  // Double-clicked: build first, in a window that says what's happening, then play.
  if (!file_exists(game)) {
    snprintf(command, sizeof command, "cmd /c \"\"%s\\Build Reginleiv.bat\"\"", here);
    run(command, here, 1, 1);
    if (!file_exists(game)) return 1;
  }
  snprintf(command, sizeof command, "\"%s\"", game);
  run(command, folder, 0, 0);
  return 0;
}
