#!/bin/sh
# scripts/test_linux.sh in a container (default debian:13; NR_TEST_IMAGE=ubuntu:26.04):
#
#   NR_DISC=/path/game.cue NR_TEST_CACHE=/private/folder scripts/test_linux_docker.sh [case...]
#
# It uses at most a quarter of the processors (NR_TEST_CPUS). The disc is only
# read; NR_TEST_CACHE (snapshots with the game's memory) and dist/linux-test
# (pictures) stay on this computer: never publish them.
set -e
ROOT=$(cd "$(dirname "$0")/.." && pwd)
IMAGE=${NR_TEST_IMAGE:-debian:13}
N=$(docker info --format '{{.NCPU}}')
CPUS=${NR_TEST_CPUS:-$((N / 4 > 0 ? N / 4 : 1))}
# Git Bash on Windows: Docker wants D:/..., and nothing changed on the way
if (cd / && pwd -W) >/dev/null 2>&1; then ROOT=$(cd "$ROOT" && pwd -W); export MSYS_NO_PATHCONV=1; W=-W; else W=; fi
OUT="$ROOT/dist/linux-test"
mkdir -p "$OUT"
MOUNT=
if [ -n "$NR_DISC" ]; then
    DIR=$(cd "$(dirname "$NR_DISC")" && pwd $W)
    CACHE=${NR_TEST_CACHE:-$OUT/cache}
    mkdir -p "$CACHE"
    CACHE=$(cd "$CACHE" && pwd $W)
    MOUNT=yes
fi
docker run --rm --cpus "$CPUS" -e JOBS="$CPUS" -e DEBIAN_FRONTEND=noninteractive -e NR_HEIGHT="$NR_HEIGHT" -e NR_CMAKE_ARGS="$NR_CMAKE_ARGS" \
    ${MOUNT:+-v "$DIR:/disc:ro"} ${MOUNT:+-v "$CACHE:/cache"} ${MOUNT:+-e "NR_DISC=/disc/$(basename "$NR_DISC")"} ${MOUNT:+-e NR_TEST_CACHE=/cache} \
    -v "$ROOT:/src:ro" -v "$OUT:/out" "$IMAGE" sh -c '
set -e
apt-get update -qq
apt-get install -y -qq --no-install-recommends build-essential cmake ninja-build libsdl3-dev libvulkan-dev python3 xvfb xauth \
    mesa-vulkan-drivers libgl1-mesa-dri libegl1 vulkan-validationlayers ca-certificates >/dev/null
mkdir -p /tmp/nrengine
tar -C /src --exclude=./gamedata --exclude="./build*" --exclude=./dist --exclude=./.git \
    --exclude="*.bin" --exclude="*.cue" --exclude="*.iso" --exclude="*.img" --exclude="*.mcd" --exclude="*.mcr" --exclude="*.nrs" \
    -cf - . | tar -C /tmp/nrengine -xf -
find /tmp/nrengine/scripts -name "*.sh" -exec sed -i "s/\r\$//" {} +
export BUILD_DIR=/tmp/build
code=0
sh /tmp/nrengine/scripts/test_linux.sh "$@" || code=$?
cp -r /tmp/build/pictures /out/ 2>/dev/null || true
exit $code
' sh "$@"
