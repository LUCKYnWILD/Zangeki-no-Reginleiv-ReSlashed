@echo off
cd /d "%~dp0"
if not exist "Zangeki no Reginleiv\Zangeki no Reginleiv.exe" (
  echo The game isn't built yet. Run "Build Reginleiv.bat" first.
  pause
  exit /b 1
)
start "" "Zangeki no Reginleiv\Zangeki no Reginleiv.exe"
