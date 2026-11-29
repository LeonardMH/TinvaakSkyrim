@echo off
rem Configure and build every Tinvaak target.
rem Usage: build.bat [releasedbg|debug]   (default releasedbg)
rem Optional build.local.bat (not in git) can set TINVAAK_DEPLOY_DIR and other local paths.
setlocal
set "ROOT=%~dp0"
set "MODE=%~1"
if "%MODE%"=="" set "MODE=releasedbg"

if exist "%ROOT%build.local.bat" call "%ROOT%build.local.bat"

rem A stale VCPKG_ROOT makes xmake look for vcpkg packages.
set "VCPKG_ROOT="

rem MSVC from Visual Studio 2026 (Build Tools 18). Release builds link CommonLibSSE-NG's
rem prebuilt release bundle (built with this MSVC; downloaded once and SHA-256 checked); debug
rem builds compile it from source. TINVAAK_COMMONLIB_PREBUILT=0 in build.local.bat compiles it
rem for release builds too. (A startup crash once blamed on the bundle was Engine Fixes; spike S8.)
set "COMMONLIB_PREBUILT="
if /i "%MODE%"=="releasedbg" if not "%TINVAAK_COMMONLIB_PREBUILT%"=="0" set "COMMONLIB_PREBUILT=1"

where xmake >nul 2>nul || set "PATH=%USERPROFILE%\xmake;%PATH%"
where xmake >nul 2>nul || (echo xmake not found & exit /b 1)

pushd "%ROOT%"
python tools\fetch_deps.py || goto :fail
xmake f -p windows -a x64 -m %MODE% --vs=2026 -y || goto :fail
xmake build -y || goto :fail
xmake project -k compile_commands >nul 2>nul
popd
echo Build OK (%MODE%)
exit /b 0

:fail
popd
echo Build FAILED
exit /b 1
