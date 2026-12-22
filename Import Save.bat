@echo off
rem Imports your Zangeki no Reginleiv save from a Wii (data.bin from an SD card) or from Dolphin
rem (data.bin from Export Wii Save, or savedata.dat). Drag the file onto this, or double-click
rem it and choose the file. The save the game has now is backed up first.
setlocal
title Import a Zangeki no Reginleiv save
cd /d "%~dp0"
set "PY="
py -3 -c "import sys; sys.exit(sys.version_info < (3, 9))" >nul 2>&1 && set "PY=py -3"
if not defined PY python -c "import sys; sys.exit(sys.version_info < (3, 9))" >nul 2>&1 && set "PY=python"
if not defined PY (
  echo Python 3 is needed. Install it from https://www.python.org/downloads/ and run this again.
  pause
  exit /b 1
)
%PY% reginleiv\import_save.py %*
echo.
pause
