# Third-party notices

## Libraries

### SDL3 / SDL2 (`nrlauncher` and `nrengine` only)

Simple DirectMedia Layer — <https://www.libsdl.org/> — used for the window,
audio and input (SDL3 preferred, SDL2 still supported). It is not included in
the source tree; it is obtained when building (Linux: the distribution's
`libsdl3`/`libsdl2` package; Windows: MSYS2 or the SDL SDK). When `SDL3.dll`
or `SDL2.dll` (or another binary form) is distributed with executables built
from this project, the zlib licence applies:

```
Copyright (C) 1997-2024 Sam Lantinga <slouken@libsdl.org>

This software is provided 'as-is', without any express or implied
warranty.  In no event will the authors be held liable for any damages
arising from the use of this software.

Permission is granted to anyone to use this software for any purpose,
including commercial applications, and to alter it and redistribute it
freely, subject to the following restrictions:

1. The origin of this software must not be misrepresented; you must not
   claim that you wrote the original software. If you use this software
   in a product, an acknowledgment in the product documentation would be
   appreciated but is not required.
2. Altered source versions must be plainly marked as such, and must not be
   misrepresented as being the original software.
3. This notice may not be removed or altered from any source distribution.
```

### stb_truetype (launcher text rendering)

`src/third_party/stb_truetype.h` v1.26 by Sean Barrett and contributors,
<https://github.com/nothings/stb>. Dual-licensed by its authors as **public
domain (Unlicense)** or **MIT**; the file keeps its original licence text at
the end. It is used to draw the launcher's text with the embedded NREngine Sans
font and, as fallback, fonts already installed on the user's system (no
system font file is distributed).

### NREngine Sans (launcher font)

`src/launcher/lfont.c` holds the TrueType data of **NREngine Sans**, an
original typeface of this project. Every outline is built geometrically by
`scripts/gen_launcher_font.py`; no third-party font, glyph or outline was
used or traced. It is covered by the project's MIT licence (`LICENSE`).

### font8x8 (in-game overlay font)

`src/ui/font8x8.c` was generated from **font8x8** by Daniel Hepper
(<https://github.com/dhepper/font8x8>), based on the IBM PC fonts by Marcel
Sondaar; **public domain**.

### fontconfig (Linux, optional)

`libfontconfig.so.1` is loaded at run time with `dlopen` to find system fonts
for the launcher (`fontconfig` package, MIT-style licence). It is not linked
or distributed.

### Operating-system components (Windows)

`d3d9.dll`, `d3d10_1.dll`, `d3d11.dll`, `d3d12.dll`, `dxgi.dll`,
`d3dcompiler_47.dll`, `opengl32.dll`, `hid.dll` and `setupapi.dll` are
Windows components loaded or linked at run time; they are not distributed
with the engine.

`src/platform/win32/d3d12_dxil.h` holds this project's own shaders
(`scenefx.fx`) compiled with Microsoft's DirectX Shader Compiler from the
Windows SDK. The compiler is a tool for maintainers (`scripts/gen_dxr.py`): it
is neither in the repository nor distributed.

### Vulkan (builds with the Vulkan renderer)

`vulkan-1.dll` and `libvulkan.so.1` are part of the graphics driver or of the
system and loaded at run time; they are not distributed. The build reads
Khronos' headers (Apache-2.0 or MIT) from the system or from a folder outside
the repository. `src/platform/vulkan/spirv.h` holds this project's own shaders
compiled with Khronos' glslang and SPIRV-Tools, tools for maintainers
(`scripts/gen_spirv.py`). Vulkan is a registered trademark of the Khronos Group
Inc.

### AMD FidelityFX FSR 1.0 and CAS (builds with `NR_FSR` / `NR_CAS` only)

The FSR 1.0 and CAS shaders are AMD's reference code: `ffx_a.h` and
`ffx_fsr1.h` from <https://github.com/GPUOpen-Effects/FidelityFX-FSR>, and
`ffx_a.h` and `ffx_cas.h` from
<https://github.com/GPUOpen-Effects/FidelityFX-CAS>. They are **not part of
the repository**. A build configured with `-DNR_FSR=ON` and/or `-DNR_CAS=ON`
embeds them, unchanged, in the executables (see `docs/BUILD.md`); such builds
are distributed under AMD's MIT licence, which is the same for both
(Copyright (c) 2021 Advanced Micro Devices, Inc. for FSR, Copyright (c) 2020
Advanced Micro Devices, Inc. for CAS):

```
Copyright (c) 2021 Advanced Micro Devices, Inc. All rights reserved.
Copyright (c) 2020 Advanced Micro Devices, Inc. All rights reserved.

Permission is hereby granted, free of charge, to any person obtaining a copy
of this software and associated documentation files (the "Software"), to deal
in the Software without restriction, including without limitation the rights
to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
copies of the Software, and to permit persons to whom the Software is
furnished to do so, subject to the following conditions:

The above copyright notice and this permission notice shall be included in
all copies or substantial portions of the Software.

THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT.  IN NO EVENT SHALL THE
AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN
THE SOFTWARE.
```

### NVIDIA DLSS and AMD FSR 2/3/4 (builds with `NR_DLSS` / `NR_FFX` only)

Neither NVIDIA's DLSS SDK (<https://github.com/NVIDIA/DLSS>, proprietary, "NVIDIA
RTX SDKs License") nor AMD's FSR SDK
(<https://github.com/GPUOpen-LibrariesAndSDKs/FidelityFX-SDK>, licence in its
`docs/license.md`) is part of the repository or of the packages. A build
configured with `-DNR_DLSS=ON` and/or `-DNR_FFX=ON` takes their declarations
from a folder outside the source tree, and at run time loads `nvngx_dlss.dll`
(Linux: `libnvidia-ngx-dlss.so`), `amd_fidelityfx_upscaler_dx12.dll` and
`amd_fidelityfx_upscaler_vk.dll` when the player has put them next to the program. The player gets them from NVIDIA and AMD under their licences.

A build that is distributed together with `nvngx_dlss.dll` must follow
NVIDIA's terms, among them the credit with NVIDIA's marks in the program and
the notice to NVIDIA before a commercial release.

NVIDIA, GeForce, RTX and DLSS are trademarks of NVIDIA Corporation; AMD,
Radeon, FidelityFX and FSR are trademarks of Advanced Micro Devices, Inc.
Neither company has part in or endorses this project.

No other third-party library is used. Wine, vkd3d, Mesa (llvmpipe), Xvfb and
llvm-mingw were used for testing and cross-compiling during development;
none of them is distributed.

## Projects whose ideas or documentation were used (no code copied)

These projects were read for reference. Everything in this repository that
relates to them was written for this project, so a later change of their
licences does not affect it.

- **RecompOne** (BlackLabelHQ, MIT) — <https://github.com/BlackLabelHQ/RecompOne>:
  the idea of asset packs that replace textures and sounds by a hash of what
  the game hands to the console hardware, and its CHD reader as a reference
  while writing `src/disc/chd.c`. Its authors do not accept AI-assisted
  contributions; nothing was contributed to it.
- **nascar-rumble-modsdk** (andreigor17, MIT; documentation reusable with
  credit) — <https://github.com/andreigor17/nascar-rumble-modsdk>: notes on
  the `Cpag` texture pages, the `Ctrk` track centre line, the car roster and a
  RAM map. Each fact used here was checked again on the user's disc with this
  engine ([FORMATS.md](docs/FORMATS.md), [RAM_MAP.md](docs/RAM_MAP.md)); its
  decompiled code and disassembly were not used.
- **MAME** — the CHD file format (BSD-3-Clause project). `chdman` was used,
  outside the repository, to make the synthetic test image
  `tests/data/chd_synth.chd` (from data generated by
  `tests/data/gen_chd_synth.py`) and to check the reader; it is not
  distributed.
- Specifications: the LZMA specification (Igor Pavlov, public domain), FLAC
  (RFC 9639), DEFLATE and zlib (RFC 1951, 1950), PNG, ECMA-130 (CD-ROM
  error correction).
- Acoustics used by the own 3D audio, from the published literature (no
  code): R. S. Woodworth's interaural time difference formula; C. P. Brown
  and R. O. Duda, "A structural model for binaural sound synthesis" (IEEE
  Trans. Speech and Audio Processing, 1998), for the head-shadow filter;
  W. C. Sabine's reverberation formula; Jot and Chaigne's feedback delay
  networks.

## Steam Audio (optional, not distributed)

- **Steam Audio** — Valve Corporation, Apache License 2.0 —
  <https://github.com/ValveSoftware/steam-audio>. An optional engine of the
  3D audio. `src/audio/steamaudio.c` is this project's code calling the
  Steam Audio C API; it is compiled only with `-DNR_STEAMAUDIO=ON` against
  the SDK's `phonon.h`, and `phonon.dll` / `libphonon.so` is loaded at run
  time. No file of the SDK is in this repository. Whoever distributes a
  build together with the library must include the Apache-2.0 licence and
  the SDK's third-party notices (`THIRDPARTY.md`).

## Reference documentation and test data

- **psx-spx** — "PlayStation Specifications" (Martin Korth / nocash and
  contributors), <https://psx-spx.consoledev.net/>. Used as the reference for
  hardware and kernel behaviour. No text was copied; some **hardware constant
  tables** were transcribed from it because they are needed to reproduce the
  hardware: the SPU Gaussian interpolation table (512 entries), the GTE UNR
  division table, the BS format Huffman codes and the MDEC zig-zag/scale
  tables. The document states that it claims no copyright on its content.
- **ps1-tests** by Jakub Czekański, <https://github.com/JaCzekanski/ps1-tests>
  (MIT licence). Its GTE test vectors (`gte/test-all`, values recorded on a real
  console) and the CPU memory access-time log (`cpu/access-time`) were used
  **locally** to validate the GTE and calibrate the CPU memory timing. No file
  of that project is included here.
- **OpenBIOS** from PCSX-Redux (<https://github.com/pcsx-redux/nugget>, MIT
  licence) was read as documentation of the retail BIOS memory-card event
  sequence; no code was copied.
- USB HID Usage Tables 1.4 and Device Class Definition for HID 1.11 (USB
  Implementers Forum) for the HID report-descriptor parser.
- [SDL_GameControllerDB](https://github.com/mdqinc/SDL_GameControllerDB) and
  the SDL forum report on DragonRise layouts were consulted for generic
  controller layouts (no data copied; SDL ships its own database).

## Local analysis tools

Ghidra supplied the function boundaries used for the [coverage
analysis](docs/FORMATS.md#coverage-of-the-reference-script). The engine
has no runtime dependency on Ghidra. Its local exports stay outside the
distribution.

## Projects consulted (no code copied)

Provided as references for how reimplementation projects are organised:

- REDRIVER2 (Driver 2 reimplementation) — its FMV player paces video by the
  stream's own frame time; the same principle guided the 0.3.0 intro fix,
  implemented independently here;
- Silent Hill decompilation / PC port — the **organisation** of disc selection
  (`gamedata/`, `disc_image`, detection by the boot executable), the launcher
  concept and the set of graphics enhancements were replicated from that
  port's documented behaviour; the implementation here is our own;
- PS2Recomp.

No code from these projects was incorporated.
