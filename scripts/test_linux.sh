#!/bin/sh
# Builds the engine on Linux and tests it: warnings as errors, every unit test,
# and with the user's disc the renderers against each other (OpenGL and
# Vulkan), Khronos' validation layer on.
#
#   NR_DISC=/path/game.cue NR_TEST_CACHE=/private/folder scripts/test_linux.sh [case...]
#
# Debian 13 / Ubuntu 26.04 packages:
#   build-essential cmake ninja-build libsdl3-dev libvulkan-dev python3 xvfb xauth
#   mesa-vulkan-drivers libgl1-mesa-dri vulkan-validationlayers
# Without a graphics card Mesa draws with the processor (llvmpipe and
# lavapipe): slow, but the pictures count. scripts/test_linux_docker.sh does
# it all in a container.
set -e
ROOT=$(cd "$(dirname "$0")/.." && pwd)
BUILD=${BUILD_DIR:-$ROOT/build}
. "$ROOT/scripts/build_folder.sh"
JOBS=${JOBS:-2}
nr_configure -G Ninja -DCMAKE_BUILD_TYPE=Release -DNR_WERROR=ON -DNR_BUILD_TESTS=ON -DNR_REQUIRE_SDL=ON -DNR_VULKAN=ON ${NR_CMAKE_ARGS:-}
cmake --build "$BUILD" --parallel "$JOBS"
ctest --test-dir "$BUILD" --output-on-failure
if [ -z "$NR_DISC" ]; then
    echo "NR_DISC is not set: the renderers were not compared"
    exit 0
fi
: "${NR_TEST_CACHE:=$BUILD/cache}"
mkdir -p "$NR_TEST_CACHE" "$BUILD/pictures"
export NR_DISC NR_TEST_CACHE NR_VK_DEBUG=1
run=
if [ -z "$DISPLAY$WAYLAND_DISPLAY" ]; then run="xvfb-run -a"; fi
# the game itself first (golden values), then the pictures
NR_TEST_GEOMETRY=1 "$BUILD/nrtests"
$run "$BUILD/nr_render_check" --height "${NR_HEIGHT:-480}" --out "$BUILD/pictures" "$ROOT/tests/render_cases.txt" "$@"
