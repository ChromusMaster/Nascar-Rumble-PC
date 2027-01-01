# Building NR Engine

This document explains, step by step, how to build NR Engine from source on
Linux (including the `.deb` package for Debian, Ubuntu and derivatives), on
Windows (MinGW-w64 or Visual Studio) and with a Linux → Windows cross
compiler. No game file is needed to build or to run the unit tests.

## 1. What gets built

| Program | Needs SDL3 or SDL2 | Purpose |
|---|---|---|
| `nrlauncher` | yes | **the program players start**. Every setting is chosen here; "Play!" starts the engine |
| `nrengine` | yes | the engine window (video, audio, controllers). It only runs when started by the launcher; if it is opened directly it starts the launcher and exits |
| `nrengine_headless` | no | the same engine without a window, for tests and diagnostics (PNG captures, WAV output, scripted input) |
| `nrtool` | no | inspection of your disc image (identification, CRC32, file list, disassembly, translation template) |
| `nrtests` and `nr_*` | no (`nr_sdl_tests`: yes) | unit and regression tests, plus the game tests when `NR_DISC` points at your disc image |
| `nr_render_check` | yes | compares the renderers with each other without showing a window; needs your disc image and a graphics card ([TESTS.md](TESTS.md#renderers-against-each-other-nr_render_check)) |
| `nr_gdb` | no | the engine behind the GDB remote protocol, for the comparison with another emulator ([TESTS.md](TESTS.md#against-another-emulator-ref_comparepy)) |

## Development rules

- **Warnings are errors in development.** Configure development builds with
  `-DNR_WERROR=ON` (the CI, `scripts/build.sh` and `scripts\build_windows.bat`
  do). Fix the code; never silence a warning with a pragma or a flag.
- **User and package builds** keep the default `NR_WERROR=OFF`, so a newer
  compiler cannot stop them; problems reach the developers through the crash
  and error reports (see [ARCHITECTURE.md](ARCHITECTURE.md#crash-and-error-reports)).
- **A quarter of the computer.** `python scripts/limit.py COMMAND` keeps a
  build (or anything else) within 25% of the processors and prints the peak:
  `python scripts/limit.py cmake --build build`. It is a rule on the owner's
  computer ([memory.md](../memory.md), "Load limit"), optional elsewhere.
- The issue address shown in those reports comes from the `origin` remote of
  the checkout at configure time (`Problem reports go to: ...` in the CMake
  output). A fork reports to itself. Override it with
  `-DNR_ISSUES_URL=https://...` and reconfigure after new commits to refresh
  the commit id in the reports.
- Rules for LLM assistants: [`memory.md`](../memory.md).

## 2. Requirements

| Item | Version | Notes |
|---|---|---|
| CMake | 3.16 or newer | validated with 4.x (MSYS2) and 3.28 |
| C compiler | any C99 compiler: GCC, Clang, MinGW-w64, MSVC 2019+ | validated 2026-12-28 with warnings as errors: GCC 16.2 (MSYS2 UCRT64, Windows x86_64) and MSVC 19.52 (Visual Studio 2026; without the SDL programs), the latter also with AddressSanitizer; again on 2026-12-30 with GCC, and in the CI with GCC on Windows and Linux (sanitizers too) and MSVC |
| SDL3 | 3.2 or newer (validated 3.4.22 on Windows) | preferred; only for `nrlauncher` and `nrengine` |
| SDL2 | 2.0.18 or newer | still supported (`-DNR_SDL_VERSION=2`) |
| OpenGL headers | none | OpenGL functions are loaded at run time through SDL; no GLEW/GLAD/libGL development package is needed |
| Vulkan headers | 1.2.162 or newer | optional, for the Vulkan renderer: `libvulkan-dev` (Debian, Ubuntu), `vulkan-headers` (Fedora, Arch), `mingw-w64-ucrt-x86_64-vulkan-headers` (MSYS2) or the Vulkan SDK. Its library is part of the graphics driver and loaded at run time. CMake says whether it found them |
| Direct3D SDK | none | Direct3D 9/10/11/12 headers come with MinGW-w64 and the Windows SDK; the DLLs are loaded at run time |
| dpkg-dev | any | only to build the `.deb` package |

Everything else (PNG, WAV, SHA-1, CRC32, ISO9660, INI, HID report parsing,
TrueType rendering through the bundled `stb_truetype.h`) is part of the source
tree. The build never downloads anything.

Optional at run time on Linux: `fontconfig` (finds system fonts for the
launcher; loaded with `dlopen`, not linked) and `fonts-noto-cjk` (needed only
to show the launcher in Chinese, Japanese or Korean). Latin texts use the
font embedded in the launcher (NREngine Sans), so no system font is needed
for English, Portuguese or Spanish.

### Launcher font (maintainers only)

`src/launcher/lfont.c` is generated and committed; building never needs
Python. To change the font, edit `scripts/gen_launcher_font.py` and run it
from the repository root (needs `fontTools` and `skia-pathops`; `brotli`
for WOFF2):

```sh
pip install fonttools skia-pathops brotli
python3 scripts/gen_launcher_font.py                 # rewrites src/launcher/lfont.c
python3 scripts/gen_launcher_font.py --out fonts     # also writes .ttf, .otf, .woff, .woff2
```

The standalone files written by `--out` are for previews and other uses only;
they are not part of the source tree.

## 3. Linux (any distribution)

### 3.1 Install the build dependencies

```sh
# Debian, Ubuntu, Linux Mint, Pop!_OS, elementary, Raspberry Pi OS
sudo apt update
sudo apt install build-essential cmake libsdl3-dev libvulkan-dev     # libsdl2-dev on older releases

# Fedora / RHEL / CentOS Stream
sudo dnf install gcc make cmake SDL3-devel vulkan-headers             # or SDL2-devel

# openSUSE
sudo zypper install gcc make cmake SDL3-devel vulkan-headers          # or libSDL2-devel

# Arch Linux / Manjaro
sudo pacman -S --needed base-devel cmake sdl3 vulkan-headers
```

### 3.2 Build with the helper script

```sh
cd Nascar-Rumble-PC
scripts/build.sh                 # Release build in ./build (warnings are errors)
scripts/build.sh Debug           # debug build, in the same folder
```

`build/` is the only build folder of the project. Every script uses it, and it
holds one configuration at a time: with another type, compiler or option it is
configured from the beginning and compiled again. By hand, that is
`cmake --fresh -S . -B build ...` (CMake 3.24 or newer). `BUILD_DIR` is there
for containers, which build outside the source tree.

The script configures with CMake, compiles with one job per CPU core and lists
the executables. It passes `-DNR_WERROR=ON` (development build; add
`-DNR_WERROR=OFF` after the build type to relax it). If SDL is missing, only
`nrengine_headless`, `nrtool` and the tests are built and the script says
which package to install.

### 3.3 Build by hand (what the script does)

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --parallel "$(nproc)"
```

Useful variables:

| Variable | Example | Effect |
|---|---|---|
| `CMAKE_BUILD_TYPE` | `Release`, `Debug`, `RelWithDebInfo` | optimisation level (default `Release`) |
| `NR_SDL_VERSION` | `AUTO`, `3`, `2` | SDL major version (`AUTO` prefers SDL3) |
| `NR_REQUIRE_SDL` | `ON` | fail instead of building without the window programs |
| `SDL3_DIR` / `SDL2_DIR` | `/opt/SDL3/lib/cmake/SDL3` | SDL installed outside the system paths |
| `CMAKE_C_COMPILER` | `clang` | choose the compiler |
| `CMAKE_INSTALL_PREFIX` | `/usr/local` | where `cmake --install` puts files |
| `NR_BUILD_SDL` (`NR_BUILD_SDL2`) | `OFF` | build only the programs without a window |
| `NR_BUILD_TESTS` | `OFF` | do not build `nrtests` |
| `NR_WERROR` | `ON` | treat compiler warnings as errors (default `OFF`; CI and `build_windows.bat` use `ON`) |
| `NR_SANITIZE` | `ON` | AddressSanitizer + UndefinedBehaviorSanitizer (GCC/Clang) |
| `NR_TEST_HOOKS` | `ON` | compile the environment-variable test hooks of `nrengine`/`nrlauncher` (never in release builds) |
| `NR_DEB_MAINTAINER` | `"Name <you@example.org>"` | Maintainer field of the `.deb` (the default is a placeholder) |
| `NR_DROP_UNUSED` | `ON` | leave unused functions and data out of the programs (linker garbage collection) |
| `NR_VULKAN` | `AUTO` (default), `ON`, `OFF` | the Vulkan renderer; `AUTO` builds it when Khronos' headers are found, `ON` stops without them |
| `NR_VULKAN_INCLUDE_DIR` | `C:\sdk\Vulkan-Headers\include` | the folder with `vulkan/vulkan_core.h`, when CMake does not find it |
| `NR_DLSS` + `NR_DLSS_SDK_DIR` | `ON`, `C:\sdk\DLSS` | DLSS on the Direct3D 12 and Vulkan renderers, with the declarations of the NVIDIA DLSS SDK kept outside the repository, see [NVIDIA DLSS and AMD FSR 2/3/4](#nvidia-dlss-and-amd-fsr-234) |
| `NR_CAS` + `NR_CAS_SDK_DIR` | `ON`, `C:\sdk\FidelityFX-CAS` | embed the AMD FidelityFX CAS code kept outside the repository, see [AMD FidelityFX FSR 1.0 and CAS](#amd-fidelityfx-fsr-10-and-cas) |
| `NR_FFX` + `NR_FFX_SDK_DIR` | `ON`, `C:\sdk\FidelityFX-SDK` | FSR 2, 3 and 4 on the Direct3D 12 and Vulkan renderers, with the declarations of the AMD FSR SDK 2.x kept outside the repository (Windows only), see [NVIDIA DLSS and AMD FSR 2/3/4](#nvidia-dlss-and-amd-fsr-234) |
| `NR_FSR` + `NR_FSR_SDK_DIR` | `ON`, `C:\sdk\FidelityFX-FSR` | embed the AMD FSR 1.0 code kept outside the repository, see [AMD FidelityFX FSR 1.0 and CAS](#amd-fidelityfx-fsr-10-and-cas) |
| `NR_ISSUES_URL` | `https://github.com/you/fork/issues/new` | where crash/error reports send users (default: from `git remote origin`) |
| `NR_UDEV_DIR` | `lib/udev/rules.d` | where the controller udev rule is installed (relative to the prefix) |

### 3.4 Run from the build folder (portable mode)

```sh
./build/nrlauncher
```

When the executables sit in a folder you can write to (and not under `/usr`,
`/opt` or, on Windows, Program Files), NR Engine runs in **portable mode**: `nrengine.ini`, memory cards,
screenshots, `gamedata/` and `mods/` live next to the executables. Put your
disc image in `build/gamedata/` or choose it with the launcher's "Browse..."
button.

### 3.5 Run the tests

```sh
cd build
ctest --output-on-failure                     # every test program, no game data needed
./nrtests                                     # the main unit tests alone
NR_DISC="/path/NASCAR Rumble (USA).cue" ./nrtests   # also the game tests with your disc (about 15 min)
```

### 3.6 Install system-wide without a package

```sh
sudo cmake --install build --prefix /usr/local
sudo udevadm control --reload-rules && sudo udevadm trigger   # controller rule
nrlauncher
```

Installed layout (prefix `/usr/local` shown):

| Path | Contents |
|---|---|
| `/usr/local/games/` | `nrlauncher`, `nrengine`, `nrengine_headless`, `nrtool` |
| `/usr/local/share/nrengine/` | `mods/` (example language pack), `nrengine.ini.example` |
| `/usr/local/share/doc/nrengine/` | README, licence, third-party notices, these documents |
| `/usr/local/share/applications/nrengine.desktop` | menu entry ("NR Engine") |
| `/usr/local/share/icons/hicolor/scalable/apps/nrengine.svg` | icon (original artwork, CC0) |
| `/usr/local/lib/udev/rules.d/70-nrengine-gamepads.rules` | read access to USB game controllers for direct reading (see [CONTROLLERS.md](CONTROLLERS.md)) |

An installed engine stores its files per user, following the XDG base
directories: settings in `~/.config/nrengine/nrengine.ini`; memory cards,
screenshots, logs, `gamedata/` and your own `mods/` in
`~/.local/share/nrengine/`. The example mods from `/usr/share/nrengine/mods`
are found as well.

Uninstall: `xargs sudo rm < build/install_manifest.txt`.

## 4. Debian / Ubuntu package (.deb)

### 4.1 Target distributions

The package is built against the oldest current stable release so that one
`.deb` installs on both supported families:

| Distribution | glibc | SDL3 package | Kernel shipped |
|---|---|---|---|
| Debian 13 "trixie" (13.7, September 2026) | 2.41 | `libsdl3-0` 3.2.10 | 6.12 LTS |
| Ubuntu 26.04 LTS "Resolute Raccoon" | 2.43 | `libsdl3-0` 3.4.2 | 7.0 |

The kernel version does not matter for this package: NR Engine is an ordinary
user-space program that talks to the kernel only through glibc, SDL3 and the
`hidraw` interface, which have been stable for many years. What decides
compatibility is the glibc version and the SDL3 version the binaries were
linked against, which is why the package is built on Debian 13.

### 4.2 One command on Debian or Ubuntu

```sh
sudo apt install build-essential cmake libsdl3-dev libvulkan-dev dpkg-dev file
scripts/build_deb.sh
```

The script configures a Release build in `build/` with prefix `/usr`,
compiles every program, runs the unit tests (no game data involved), runs
CPack with the DEB generator (`dpkg-shlibdeps` fills `Depends:` with the
libraries the binaries actually use) and writes
`dist/nrengine_<version>_<arch>.deb`.

### 4.3 From Windows (Docker Desktop)

The `.deb` must be built by a Linux toolchain. With Docker Desktop running:

```bat
scripts\build_deb_docker.bat
```

or, from a Linux or WSL shell, `scripts/build_deb_docker.sh`. Both start a
throw-away `debian:13` container, install the build dependencies, copy the
source tree (read-only mount), run `scripts/build_deb.sh` and write the
package to `dist\`. Another image can be passed as the first argument (for
example `ubuntu:26.04`); a package built on a newer distribution does not
install on an older one.

### 4.4 By hand

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release -DCMAKE_INSTALL_PREFIX=/usr -DNR_SDL_VERSION=3
cmake --build build --parallel "$(nproc)"
cd build && cpack -G DEB
```

With an SDL3 built from source (no `libsdl3-dev` package for `dpkg-shlibdeps`
to query) add `-DNR_DEB_SHLIBDEPS=OFF`; the fixed list
`libc6 (>= 2.34), libsdl3-0 (>= 3.2.0)` is used instead.

### 4.5 Check and install

```sh
dpkg-deb -f         dist/nrengine_*_amd64.deb
dpkg-deb --contents dist/nrengine_*_amd64.deb
sudo apt install ./dist/nrengine_*_amd64.deb
nrlauncher
sudo apt remove nrengine
```

Package details:

| Field | Value |
|---|---|
| Name | `nrengine` |
| Section / priority | `games` / `optional` |
| Depends | computed by `dpkg-shlibdeps` (libc6, libsdl3-0) |
| Recommends | `fontconfig`, `fonts-noto-cjk` |
| Suggests | `libgl1`, `libegl1` (OpenGL driver), `libvulkan1`, `mesa-vulkan-drivers` (Vulkan) |
| Maintainer | `NR_DEB_MAINTAINER` (set a real "Name <e-mail>" before distributing) |
| Maintainer scripts | `postinst` reloads the udev rules and the icon cache |

The package **contains no game data**. After installing, each user selects
their own disc image in the launcher (or copies it to
`~/.local/share/nrengine/gamedata/`).

To build for another architecture (for example `arm64` on a Raspberry Pi 4/5
with 64-bit Raspberry Pi OS), run the same commands on that machine; the
engine is portable C99 and does not use x86-specific code.

## 5. Windows

### 5.1 MSYS2 UCRT64 (recommended; what the CI uses)

1. Install [MSYS2](https://www.msys2.org/) (`winget install MSYS2.MSYS2`).
2. In the "MSYS2 UCRT64" shell (package names are lower case):
   ```sh
   pacman -S --needed mingw-w64-ucrt-x86_64-gcc mingw-w64-ucrt-x86_64-cmake mingw-w64-ucrt-x86_64-ninja mingw-w64-ucrt-x86_64-sdl3
   ```
3. In the source folder:
   ```sh
   cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release -DNR_WERROR=ON -DNR_SDL_VERSION=3 -DNR_REQUIRE_SDL=ON
   cmake --build build
   ctest --test-dir build --output-on-failure
   ```
   From PowerShell, put `C:\msys64\ucrt64\bin` first in `PATH` and run the
   same commands. An old MinGW.org toolchain (`C:\MinGW`, GCC 6.x, 32-bit)
   lacks the headers the project needs; do not use it.
4. Start `build\nrlauncher.exe`. Copy `SDL3.dll` from `C:\msys64\ucrt64\bin`
   next to the executables before distributing them.

### 5.1b MinGW-w64 / llvm-mingw with an SDL SDK

`scripts\build_windows.bat <SDL SDK folder>` finds the SDL3 or SDL2 CMake
package in an extracted SDK (`SDL3-devel-*-mingw.zip` or `-VC.zip`), builds
with warnings treated as errors and runs the tests:

```bat
scripts\build_windows.bat C:\libs\SDL3
```

The SDL DLL is copied next to the executables. The script reports which C
runtime the compiler in `PATH` uses (see 5.3).

### 5.2 Visual Studio 2019/2022

1. Install Visual Studio with the "Desktop development with C++" workload
   (includes CMake and the Windows SDK).
2. Download `SDL3-devel-3.x-VC.zip` and extract it.
3. In "x64 Native Tools Command Prompt for VS":
   ```bat
   scripts\build_windows.bat C:\libs\SDL3
   ```
   The executables are in `build\Release\`.

   Alternatively open the source folder with "File → Open → Folder" and let
   Visual Studio configure CMake; set `SDL3_DIR` to the folder that holds
   `SDL3Config.cmake` in `CMakeSettings.json`.

> MSVC builds were **not** tested for this release. The code is plain C99
> with designated initialisers, which MSVC 2019+ accepts; report any
> error with the compiler output.

### 5.3 Windows 7 to Windows 11

The executables target Windows 7 SP1 and later (`_WIN32_WINNT=0x0601` is
defined for every Windows build, so an API newer than Windows 7 is a compile
error instead of a start-up failure). The imports of `nrengine.exe`,
`nrlauncher.exe` and `nrengine_headless.exe` were checked: `kernel32`,
`user32`, `shell32`, `comdlg32`, `bcrypt`, `hid` and `setupapi` functions that
all exist on Windows 7. Direct3D 10/11, DXGI and the shader compiler are
loaded at run time; Direct3D 12 exists only on Windows 10 and later, and on
older systems the engine falls back to Direct3D 11, OpenGL, Direct3D 9 or the
software renderer. SDL3 supports every desktop Windows version back to XP.

The C runtime depends on the toolchain:

| Toolchain | C runtime | Windows 7 / 8 / 8.1 |
|---|---|---|
| MinGW-w64 "UCRT" builds (WinLibs UCRT, MSYS2 UCRT64, llvm-mingw `ucrt`) | Universal CRT (`api-ms-win-crt-*.dll`) | needs update KB2999226 or a later cumulative update |
| MinGW-w64 "MSVCRT" builds (WinLibs MSVCRT, MSYS2 MINGW64, llvm-mingw `msvcrt`) | `msvcrt.dll` | works without updates |
| Visual Studio | Universal CRT | needs KB2999226 |

`scripts\build_windows.bat` reports which runtime the compiler in `PATH`
uses. For a release meant to run on an unpatched Windows 7, build with an
MSVCRT toolchain. Windows 7 needs SP1 and, for the Direct3D 11 renderer,
the Platform Update (KB2670838); without it the engine uses another renderer.

### 5.4 What the Windows build uses

- Direct3D 9/10/11/12, DXGI and `d3dcompiler_47.dll` are loaded at run time;
  a missing component only disables that renderer.
- OpenGL and Vulkan come from the graphics driver (`opengl32.dll`,
  `vulkan-1.dll`).
- Direct USB controller reading uses `hid.dll` and `setupapi.dll`, part of
  every Windows version since XP. No driver installation is needed.
- Files: portable mode when the folder of the executables is writable and not
  under Program Files (settings and saves next to them); otherwise
  `%APPDATA%\NREngine`.
- Crash reports (`nrengine-crash-<date>.txt`) go to the same folder.

## 6. Cross-compiling Linux → Windows

```sh
# llvm-mingw from https://github.com/mstorsjo/llvm-mingw/releases, extracted to /opt/llvm-mingw
# SDL2-devel-2.30.9-mingw.zip extracted to /opt/SDL2-2.30.9
cmake -S . -B build \
  -DCMAKE_TOOLCHAIN_FILE=cmake/mingw-w64-x86_64.cmake \
  -DMINGW_ROOT=/opt/llvm-mingw \
  -DSDL2_ROOT=/opt/SDL2-2.30.9/x86_64-w64-mingw32 \
  -DCMAKE_BUILD_TYPE=Release
cmake --build build --parallel "$(nproc)"
```

This path was used for earlier releases (executed under Wine for testing);
it was not re-run for the current branch. Distribute the SDL DLL (zlib
licence, see `THIRD_PARTY_NOTICES.md`) together with the `.exe` files.

## 7. Troubleshooting

| Message | Cause and fix |
|---|---|
| `SDL3 development package not found` / only the headless programs are built | install `libsdl3-dev` (Linux) or `mingw-w64-ucrt-x86_64-sdl3` (MSYS2), or pass the SDK folder; `-DNR_SDL_VERSION=2` for SDL2 |
| `error: ... [-Werror=...]` | a development build found a warning: fix the code (see "Development rules"); a user build can use `-DNR_WERROR=OFF` |
| `bcrypt.h: No such file or directory`, `REFIID` errors | an obsolete MinGW.org toolchain is first in `PATH`; use MSYS2 UCRT64 |
| `Could NOT find Threads` | install the compiler's development files (`build-essential`) |
| launcher shows squares instead of Chinese/Japanese/Korean letters | install `fonts-noto-cjk` (Linux); on Windows the system fonts are used |
| `OpenGL 3.3 core context: ...` in the log | the driver has no OpenGL 3.3; the engine falls back to the software renderer automatically. Update the driver or choose "Software" |
| `permission denied for /dev/hidrawN` | install the udev rule (see [CONTROLLERS.md](CONTROLLERS.md)) or use the controller through the system driver |
| `dpkg-shlibdeps: error: no dependency information found` | build from a clean folder with the distribution's own compiler and SDL package |
| MSVC: `LNK1235` (corrupt or invalid COFF symbol table) in `nrcore.lib`, now and then | build again (the file was found intact each time, so a link most likely read it while it was being written). Two tests of the cause: build `--target nrcore` first and then the rest; or exclude the build folder (only that one) from the antivirus' real-time scan. The exclusion lowers the protection of that folder: it is the user's decision, and if the error comes back anyway the antivirus was not the cause and the exclusion should be removed |

## 8. Reproducibility

- Plain C99, no code generation at build time and no downloads. The only
  build-time inputs besides the sources are the git commit id and the
  `origin` URL, read at configure time for the problem reports.
- The emulation is deterministic: the same image and the same scripted input
  give the same VRAM, frame by frame. The regression tests compare VRAM CRC32
  values with `tests/golden_slus01068.txt` (see [TESTS.md](TESTS.md)).
- Real time only affects the presentation pace in the window; the emulated
  machine always advances in whole video frames.

## Steam Audio

The 3D audio ([AUDIO.md](AUDIO.md)) has its own processing and, optionally,
Valve's Steam Audio (Apache-2.0) as a second engine. The SDK is never copied
into this repository: download `steamaudio_<version>.zip` from
<https://github.com/ValveSoftware/steam-audio/releases> (checked with 4.8.1),
unpack it **outside** the source tree and add:

```
-DNR_STEAMAUDIO=ON -DNR_STEAMAUDIO_SDK_DIR=<folder>/steamaudio
```

Only `include/phonon.h` is used at build time; `phonon.dll` (Windows) or
`libphonon.so` (Linux) is loaded at run time from the programs' folder (on
Windows x64 the build copies the SDK's DLL next to `nrengine_headless` for
development). A package that ships the library must also ship its licence
and notices (`THIRDPARTY.md` of the SDK). Without the option, or without the
library at run time, `engine = steam` falls back to the engine's own
processing with a message in the log.

## Shaders of the Vulkan renderer

They are kept compiled in `src/platform/vulkan/spirv.h`. Only after a change to
`src/platform/gl_shaders.h` or `src/render/scenefx.fx` a maintainer needs
`glslangValidator`, `spirv-opt` and `spirv-val` (packages `glslang-tools` and
`spirv-tools`; `mingw-w64-ucrt-x86_64-glslang` and `-spirv-tools`):

```
python scripts/gen_scenefx.py                                  # scenefx.fx only
cmake --build build --target nr_scene_tests
python scripts/gen_spirv.py build/nr_scene_tests
python scripts/gen_dxr.py build/nr_scene_tests.exe             # Windows: the rays of Direct3D 12
```

The test `scene` says when one of the two is out of date.

## AMD FidelityFX FSR 1.0 and CAS

The FSR 1.0 window scaling and the CAS sharpening of the GPU renderers use
AMD's reference shaders (MIT licence). They are never copied into this
repository; get them once, in a folder **outside** the source tree:

```
git clone --depth 1 https://github.com/GPUOpen-Effects/FidelityFX-FSR.git
git clone --depth 1 https://github.com/GPUOpen-Effects/FidelityFX-CAS.git
```

Then add to the CMake command line (any generator, any platform):

```
-DNR_FSR=ON -DNR_FSR_SDK_DIR=<folder>/FidelityFX-FSR
-DNR_CAS=ON -DNR_CAS_SDK_DIR=<folder>/FidelityFX-CAS
```

CMake checks for `ffx-fsr/ffx_a.h` + `ffx-fsr/ffx_fsr1.h` and
`ffx-cas/ffx_a.h` + `ffx-cas/ffx_cas.h`, prints `AMD FSR 1.0 code: ...
(embedded)` / `AMD CAS code: ... (embedded)` and writes
`<build>/generated/nr_ffx_src.c`, which holds those headers as byte arrays
(do not commit it). The GPU renderers compile them at start; nothing else is
needed at run time. For the Vulkan renderer the build compiles them itself, with
`glslangValidator`; without it that renderer goes without the two passes. The FidelityFX SDK 1.x is not accepted for these two: its
headers are a different set (`ffx_core.h`).

The licence of the AMD code applies to builds made this way: its text is in
[THIRD_PARTY_NOTICES.md](../THIRD_PARTY_NOTICES.md), and `cmake --install`
also installs AMD's licence files next to the documentation. Builds without
these options are complete; they only log "FSR 1.0 not used" / "CAS not used"
when the setting is on.

## NVIDIA DLSS and AMD FSR 2/3/4

The Direct3D 12 and Vulkan renderers run them through the vendors' own libraries
([GRAPHICS.md](GRAPHICS.md#temporal-upscalers-dlss-fsr-2-fsr-3-fsr-4)). The build takes the declarations from
their SDKs; nothing of them is linked, embedded, installed or committed. Get
the SDKs once, in a folder **outside** the source tree, and accept their
licences:

```
git clone --depth 1 --branch v310.9.16 https://github.com/NVIDIA/DLSS.git
git clone --depth 1 --branch v2.4.0 https://github.com/GPUOpen-LibrariesAndSDKs/FidelityFX-SDK.git
```

Then add to the CMake command line:

```
-DNR_DLSS=ON -DNR_DLSS_SDK_DIR=<folder>/DLSS
-DNR_FFX=ON -DNR_FFX_SDK_DIR=<folder>/FidelityFX-SDK
```

Each works without the other. CMake checks for `include/nvsdk_ngx.h` and
`Kits/FidelityFX/upscalers/include/ffx_upscale.h`; `NR_FFX` is for Windows only.
Built and run with GCC; with MSVC the files compile without a warning, but no
whole engine was linked with it (the MSVC build here has no SDL).
To run them, copy `lib/Windows_x86_64/rel/nvngx_dlss.dll` and, from
`Kits/FidelityFX/signedbin`, `amd_fidelityfx_upscaler_dx12.dll` (Direct3D 12)
and `amd_fidelityfx_upscaler_vk.dll` (Vulkan) next to `nrengine.exe`. The release packages do not hold these files: the player
supplies them ([CONFIG.md](CONFIG.md#dlss-and-fsr-the-file-you-supply)).
Who distributes a build together with NVIDIA's file takes on NVIDIA's terms
(credit with NVIDIA's marks in the program, notice before a commercial
release).

Builds without these options are complete and hide the rows in the launcher.

## Private race diagnostics

Start with a separate Release build using `-DNR_BUILD_SDL=OFF` and
`-DNR_WERROR=ON`. Keep the normal test build available for comparison.
The [capture and replay procedure](FORMATS.md#private-strict-race-validation)
uses two additional build directories.

| CMake setting | Purpose |
| --- | --- |
| `NR_CAPTURE_LOCAL_CODE=ON` | Enable capture. The environment variable of the same name supplies the private output path. |
| `NR_RACE_AOT_MAP` | Select the local map for a strict build of `nrengine_headless`. |
| `NR_AUDIT=ON` | Enable single-threaded instrumentation for the private validation build. |
| `NR_NATIVE_TEST_BUILD=ON` | Player test build: CPU x1, original fps and GPU timing are fixed whatever the settings say, and the experimental native race routines are always on. Not for release packages. |

Keep generated source and linked executables out of packages.
