#!/bin/sh
# scripts/build_deb.sh in a container (default debian:13; NR_DEB_IMAGE=ubuntu:26.04,
# or the first argument). It uses at most a quarter of the processors (NR_TEST_CPUS).
set -e
ROOT=$(cd "$(dirname "$0")/.." && pwd)
IMAGE=${1:-${NR_DEB_IMAGE:-debian:13}}
N=$(docker info --format '{{.NCPU}}')
CPUS=${NR_TEST_CPUS:-$((N / 4 > 0 ? N / 4 : 1))}
OWNER="$(id -u):$(id -g)"
# Git Bash on Windows: Docker wants D:/..., and nothing changed on the way; the files there have no owner
if (cd / && pwd -W) >/dev/null 2>&1; then ROOT=$(cd "$ROOT" && pwd -W); export MSYS_NO_PATHCONV=1; OWNER=; fi
mkdir -p "$ROOT/dist"
docker run --rm --cpus "$CPUS" -e OWNER="$OWNER" -v "$ROOT:/src:ro" -v "$ROOT/dist:/dist" "$IMAGE" sh -c '
set -e
export DEBIAN_FRONTEND=noninteractive
apt-get update -qq
apt-get install -y -qq --no-install-recommends build-essential cmake libsdl3-dev libvulkan-dev dpkg-dev file ca-certificates >/dev/null
# copy the sources only: never the game images, build folders or packages
mkdir -p /tmp/nrengine
tar -C /src --exclude=./gamedata --exclude="./build*" --exclude=./dist --exclude=./.git \
    --exclude="*.bin" --exclude="*.cue" --exclude="*.iso" --exclude="*.img" --exclude="*.mcd" --exclude="*.mcr" --exclude="*.nrs" \
    -cf - . | tar -C /tmp/nrengine -xf -
# a checkout on Windows may have its line ends
find /tmp/nrengine/scripts /tmp/nrengine/packaging -type f \( -name "*.sh" -o -name postinst -o -name "*.rules" -o -name "*.desktop" \) -exec sed -i "s/\r\$//" {} +
mkdir -p /tmp/out
BUILD_DIR=/tmp/build-deb DIST_DIR=/tmp/out sh /tmp/nrengine/scripts/build_deb.sh
cp /tmp/out/*.deb /dist/
if [ -n "$OWNER" ]; then for f in /tmp/out/*.deb; do chown "$OWNER" "/dist/$(basename "$f")"; done; fi
'
