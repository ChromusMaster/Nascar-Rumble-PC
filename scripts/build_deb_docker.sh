#!/bin/sh
set -e
ROOT=$(cd "$(dirname "$0")/.." && pwd)
IMAGE=${NR_DEB_IMAGE:-debian:13}
docker run --rm -v "$ROOT:/src:ro" -v "$ROOT/dist:/dist" "$IMAGE" sh -c '
set -e
export DEBIAN_FRONTEND=noninteractive
apt-get update -qq
apt-get install -y -qq --no-install-recommends build-essential cmake libsdl3-dev libvulkan-dev dpkg-dev file ca-certificates >/dev/null
# copy the sources only: never the game images, build folders or packages
mkdir -p /tmp/nrengine
tar -C /src --exclude=./gamedata --exclude="./build*" --exclude=./dist --exclude=./.git \
    --exclude="*.bin" --exclude="*.cue" --exclude="*.iso" --exclude="*.img" --exclude="*.mcd" --exclude="*.mcr" --exclude="*.nrs" \
    -cf - . | tar -C /tmp/nrengine -xf -
BUILD_DIR=/tmp/build-deb DIST_DIR=/dist sh /tmp/nrengine/scripts/build_deb.sh
chown -R '"$(id -u):$(id -g)"' /dist
'
