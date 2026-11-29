@echo off
rem Copy the build into TINVAAK_DEPLOY_DIR (set in build.local.bat).
rem Usage: deploy.bat [releasedbg|debug] [--dev]
setlocal
set "ROOT=%~dp0"
set "MODE=%~1"
if "%MODE%"=="" set "MODE=releasedbg"
if exist "%ROOT%build.local.bat" call "%ROOT%build.local.bat"
python "%ROOT%tools\deploy.py" --mode %MODE% %2 %3
