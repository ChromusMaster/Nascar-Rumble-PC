#!/bin/sh
# Installs the .deb of dist/ on a clean system, as a player would, starts it and
# removes it again:
#
#   [NR_DISC=/path/game.cue] scripts/test_deb_docker.sh [image...]
#
# Default images: debian:13 and ubuntu:26.04, fresh from Docker. With NR_DISC the
# launcher is opened on a screen of its own (Xvfb), "Play!" is clicked and the
# game has to come up, drawn by Mesa with the processor. The disc is only read;
# the pictures go to dist/linux-test (they show the game: keep them).
set -e
ROOT=$(cd "$(dirname "$0")/.." && pwd)
N=$(docker info --format '{{.NCPU}}')
CPUS=${NR_TEST_CPUS:-$((N / 4 > 0 ? N / 4 : 1))}
if (cd / && pwd -W) >/dev/null 2>&1; then ROOT=$(cd "$ROOT" && pwd -W); export MSYS_NO_PATHCONV=1; W=-W; else W=; fi
OUT="$ROOT/dist/linux-test"
mkdir -p "$OUT"
DIR=
if [ -n "$NR_DISC" ]; then DIR=$(cd "$(dirname "$NR_DISC")" && pwd $W); fi
[ $# -gt 0 ] || set -- debian:13 ubuntu:26.04
bad=0
for IMAGE; do
    echo "=== $IMAGE"
    docker run --rm --cpus "$CPUS" -e DEBIAN_FRONTEND=noninteractive -e NAME="$(echo "$IMAGE" | tr ':/' '--')" \
        ${DIR:+-v "$DIR:/disc:ro"} ${DIR:+-e "NR_DISC=/disc/$(basename "$NR_DISC")"} \
        -v "$ROOT/dist:/dist:ro" -v "$OUT:/out" -v "$ROOT/scripts:/scripts:ro" "$IMAGE" \
        sh -c 'sed "s/\r\$//" /scripts/test_deb.sh > /tmp/test_deb.sh && sh /tmp/test_deb.sh' || { echo "=== $IMAGE: FAILED"; bad=1; }
done
exit $bad
