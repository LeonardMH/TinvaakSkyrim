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

rem CommonLibSSE-NG is compiled from source. Its prebuilt bundle needs a newer MSVC
rem toolset than VS 2022 17.14 (the link fails on __std_replace_copy_2). Set
rem TINVAAK_COMMONLIB_PREBUILT=1 in build.local.bat to try the bundle anyway.
set "COMMONLIB_PREBUILT=%TINVAAK_COMMONLIB_PREBUILT%"

where xmake >nul 2>nul || set "PATH=%USERPROFILE%\xmake;%PATH%"
where xmake >nul 2>nul || (echo xmake not found & exit /b 1)

pushd "%ROOT%"
python tools\fetch_deps.py || goto :fail
xmake f -p windows -a x64 -m %MODE% -y || goto :fail
xmake build -y || goto :fail
xmake project -k compile_commands >nul 2>nul
popd
echo Build OK (%MODE%)
exit /b 0

:fail
popd
echo Build FAILED
exit /b 1
