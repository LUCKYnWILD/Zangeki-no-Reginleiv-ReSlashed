@echo off
setlocal
title Build Zangeki no Reginleiv
cd /d "%~dp0"
set "PY="
py -3 -c "import ssl, sys; sys.exit(sys.version_info < (3, 9))" >nul 2>&1 && set "PY=py -3"
if not defined PY python -c "import ssl, sys; sys.exit(sys.version_info < (3, 9))" >nul 2>&1 && set "PY=python"
if not defined PY (
  echo Python 3 is needed. Installing it now.
  winget install --id Python.Python.3.12 -e --scope user --accept-source-agreements --accept-package-agreements
  echo.
  echo If Python installed, close this window and run "Build Reginleiv.bat" again.
  pause
  exit /b 1
)
%PY% reginleiv\setup.py %*
echo.
pause
