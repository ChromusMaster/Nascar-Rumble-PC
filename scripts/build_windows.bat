@echo off
setlocal
for %%I in ("%~dp0..") do set "NR_ROOT=%%~fI"
set "NR_SDK=%~1"
set "NR_TYPE=%~2"
if "%NR_TYPE%"=="" set "NR_TYPE=Release"
if /i not "%NR_TYPE%"=="Release" if /i not "%NR_TYPE%"=="Debug" (
  echo error: configuration must be Release or Debug.
  exit /b 1
)
if "%NR_SDK%"=="" (
  echo usage: scripts\build_windows.bat C:\path\to\SDL3 [Release^|Debug]
  echo An SDL2 development package is also supported.
  exit /b 1
)
where cmake >nul 2>nul
if errorlevel 1 (
  echo error: CMake 3.16 or newer must be in PATH.
  exit /b 1
)
set "NR_SDL_DIR="
call :candidate "%NR_SDK%\x86_64-w64-mingw32\lib\cmake\SDL3" 3 mingw
call :candidate "%NR_SDK%\lib\cmake\SDL3" 3 msvc
call :candidate "%NR_SDK%\cmake\SDL3" 3 msvc
call :candidate "%NR_SDK%\cmake" 3 msvc
call :candidate "%NR_SDK%" 3 msvc
call :candidate "%NR_SDK%\x86_64-w64-mingw32\lib\cmake\SDL2" 2 mingw
call :candidate "%NR_SDK%\lib\cmake\SDL2" 2 msvc
call :candidate "%NR_SDK%\cmake\SDL2" 2 msvc
call :candidate "%NR_SDK%\cmake" 2 msvc
call :candidate "%NR_SDK%" 2 msvc
if not defined NR_SDL_DIR (
  echo error: no SDL3Config.cmake, sdl3-config.cmake, SDL2Config.cmake or sdl2-config.cmake found.
  echo Extract a complete SDL development package. A runtime DLL or a documentation folder is insufficient.
  exit /b 1
)
rem build\ is the only build folder: another configuration than the last one starts it from the beginning
set "NR_BUILD=%NR_ROOT%\build"
set "NR_CONF=%NR_STYLE% %NR_TYPE% %NR_SDL_DIR%"
set "NR_LAST="
if exist "%NR_BUILD%\nr_configuration.txt" set /p NR_LAST=<"%NR_BUILD%\nr_configuration.txt"
echo == SDL%NR_SDL_MAJOR% package: %NR_SDL_DIR%
if not exist "%NR_BUILD%\CMakeCache.txt" goto configure
if "%NR_LAST%"=="%NR_CONF%" goto configure
echo == not the configuration of the last time: configuring build from the beginning
del /q "%NR_BUILD%\CMakeCache.txt"
if exist "%NR_BUILD%\CMakeFiles" rmdir /s /q "%NR_BUILD%\CMakeFiles"
:configure
if "%NR_STYLE%"=="mingw" goto mingw
echo == configuring for Visual Studio x64
cmake -S "%NR_ROOT%" -B "%NR_BUILD%" -A x64 -DNR_WERROR=ON -DNR_BUILD_SDL=ON -DNR_REQUIRE_SDL=ON -DNR_SDL_VERSION=%NR_SDL_MAJOR% "-DSDL%NR_SDL_MAJOR%_DIR=%NR_SDL_DIR%"
goto build
:mingw
where gcc >nul 2>nul
if errorlevel 1 (
  echo error: this package requires an x86_64 MinGW GCC toolchain in PATH.
  exit /b 1
)
echo == configuring for MinGW x64
cmake -S "%NR_ROOT%" -B "%NR_BUILD%" -G "MinGW Makefiles" -DCMAKE_BUILD_TYPE=%NR_TYPE% -DNR_WERROR=ON -DNR_BUILD_SDL=ON -DNR_REQUIRE_SDL=ON -DNR_SDL_VERSION=%NR_SDL_MAJOR% "-DSDL%NR_SDL_MAJOR%_DIR=%NR_SDL_DIR%"
:build
if errorlevel 1 exit /b 1
>"%NR_BUILD%\nr_configuration.txt" echo %NR_CONF%
cmake --build "%NR_BUILD%" --config %NR_TYPE% --parallel
if errorlevel 1 exit /b 1
set "NR_BIN=%NR_BUILD%"
if "%NR_STYLE%"=="msvc" if exist "%NR_BUILD%\%NR_TYPE%\nrlauncher.exe" set "NR_BIN=%NR_BUILD%\%NR_TYPE%"
if not exist "%NR_BIN%\nrlauncher.exe" (
  echo error: nrlauncher.exe was not built.
  exit /b 1
)
if not exist "%NR_BIN%\nrengine.exe" (
  echo error: nrengine.exe was not built.
  exit /b 1
)
echo == unit tests
ctest --test-dir "%NR_BUILD%" -C %NR_TYPE% --output-on-failure
if errorlevel 1 exit /b 1
if "%NR_STYLE%"=="mingw" call :crt_notice
echo Executables are in "%NR_BIN%".
echo Start nrlauncher.exe. A shared SDL%NR_SDL_MAJOR% runtime is copied automatically by CMake.
exit /b 0
:crt_notice
gcc -dumpspecs 2>nul | findstr /i /c:"ucrt" >nul
if errorlevel 1 (
  echo == C runtime: msvcrt.dll, available on every Windows version from Windows 7 to Windows 11.
) else (
  echo == C runtime: Universal CRT. Windows 10 and 11 include it. Windows 7 SP1, 8 and 8.1 need update KB2999226
  echo    or a newer cumulative update. Use an MSVCRT-based MinGW-w64 toolchain to avoid that requirement.
)
exit /b 0
:candidate
if defined NR_SDL_DIR exit /b 0
if exist "%~1\SDL%~2Config.cmake" goto found
if exist "%~1\sdl%~2-config.cmake" goto found
exit /b 0
:found
set "NR_SDL_DIR=%~1"
set "NR_SDL_MAJOR=%~2"
set "NR_STYLE=%~3"
exit /b 0
