#!/bin/sh
# The part of test_deb_docker.sh inside the container: a clean Debian or Ubuntu.
# It installs and removes packages: never run it on a computer in use.
set -e
[ -d /dist ] && [ -d /out ] || { echo "run scripts/test_deb_docker.sh"; exit 2; }
say() { echo "  $*"; }
die() { echo "  FAILED: $*"; exit 1; }
DEB=$(ls /dist/nrengine_*_"$(dpkg --print-architecture)".deb | tail -n 1)
apt-get update -qq
cp "$DEB" /tmp/nrengine.deb            # apt reads as another user
apt-get install -y -qq --no-install-recommends /tmp/nrengine.deb >/tmp/apt.log 2>&1 || { tail -n 20 /tmp/apt.log; die "apt could not install $DEB"; }
say "installed: $(dpkg-query -W -f '${Package} ${Version}, ${Installed-Size} KB' nrengine)"
say "libraries: $(dpkg-query -W -f '${Depends}' nrengine)"
# (the images of Ubuntu and Debian for containers leave documentation out on purpose)
if dpkg -V nrengine | grep -v "missing .* /usr/share/doc/" | grep .; then die "dpkg -V: files differ"; fi
for p in nrlauncher nrengine nrengine_headless nrtool; do
    [ -x "/usr/games/$p" ] || die "$p is missing"
    if ldd "/usr/games/$p" | grep "not found"; then die "$p lacks a library"; fi
done
[ -f /usr/share/applications/nrengine.desktop ] || die "no menu entry"
[ -f /usr/lib/udev/rules.d/70-nrengine-gamepads.rules ] || die "no udev rule"
if find $(dpkg -L nrengine) -maxdepth 0 -type f \( -name "*.bin" -o -name "*.cue" -o -name "*.mcd" -o -name "SCPH*" \) 2>/dev/null | grep .; then die "game files in the package"; fi
useradd -m player
as_player() { su player -c "PATH=/usr/games:\$PATH; $1"; }
as_player "nrtool" >/dev/null 2>&1 || true
as_player "nrengine_headless --help" 2>&1 | grep -q input-script || die "nrengine_headless does not start"
say "programs start as an ordinary user"
if [ -n "$NR_DISC" ]; then
    as_player "nrtool info '$NR_DISC'" | sed "s/^/    /"
    as_player "cd && nrengine_headless '$NR_DISC' --frames 400 --vram-at 400 --screenshot-dir /tmp/player" >/tmp/headless.log 2>&1 || { tail -n 5 /tmp/headless.log; die "the game does not run"; }
    say "400 fields of the game without a window"
    apt-get install -y -qq --no-install-recommends xvfb xauth xdotool x11-utils imagemagick procps libgl1 libegl1 libgl1-mesa-dri libvulkan1 mesa-vulkan-drivers >/dev/null 2>&1
    for r in opengl vulkan; do
        cat > /tmp/window.sh <<X
cd; PATH=/usr/games:\$PATH; export XDG_RUNTIME_DIR=/tmp/run-player SDL_AUDIO_DRIVER=dummy
mkdir -p \$XDG_RUNTIME_DIR ~/.config/nrengine
printf '[game]\ndisc = $NR_DISC\n[video]\nrenderer = $r\nfullscreen = 0\n' > ~/.config/nrengine/nrengine.ini
nrlauncher > /tmp/launcher.log 2>&1 &
i=0; while ! xdotool search --name "NR Engine" > /tmp/win 2>/dev/null; do i=\$((i+1)); [ \$i -lt 60 ] || exit 3; sleep 0.5; done
sleep 3
w=\$(head -n 1 /tmp/win)
import -window root /tmp/shot-launcher.png
eval \$(xdotool getwindowgeometry --shell \$w)
xdotool mousemove \$((X + WIDTH * 776 / 972)) \$((Y + HEIGHT * 616 / 648)) sleep 0.3 mousedown 1 sleep 0.2 mouseup 1
i=0; while ! pgrep -x nrengine >/dev/null; do i=\$((i+1)); [ \$i -lt 40 ] || exit 4; sleep 0.5; done
sleep 30
pgrep -x nrengine >/dev/null || exit 5
import -window root /tmp/shot-$r.png
pkill -x nrengine; sleep 2; pkill -x nrlauncher || true
exit 0
X
        code=0
        rm -f /tmp/win /tmp/shot-*.png
        su player -c "xvfb-run -a -s '-screen 0 1280x960x24' sh /tmp/window.sh" || code=$?
        for l in $(find /home/player -name "nrengine.log"); do grep -i -m 3 "renderer\|device\|error" "$l" | sed "s/^/    /" || true; done
        for l in launcher $r; do if [ -f "/tmp/shot-$l.png" ]; then cp "/tmp/shot-$l.png" "/out/$NAME-$l.png"; chmod a+rw "/out/$NAME-$l.png"; fi; done
        case $code in
        0) ;;
        3) cat /tmp/launcher.log; die "$r: the launcher shows no window" ;;
        4) cat /tmp/launcher.log; die "$r: Play! starts nothing" ;;
        *) die "$r: the game's window ended by itself ($code)" ;;
        esac
        if find /home/player -name nrengine.log -exec grep -h "could not be used" {} + | grep .; then die "$r: another renderer took over"; fi
        colors=$(identify -format %k "/out/$NAME-$r.png")
        [ "$colors" -gt 50 ] || die "$r: the window is empty ($colors colours)"
        say "$r: launcher, Play!, half a minute of the game in its window ($colors colours)"
    done
fi
# and away again
apt-get purge -y -qq nrengine >/dev/null 2>&1
if find /usr /etc -iname "*nrengine*" | grep .; then die "files left behind"; fi
say "removed without a trace; the player's own folder stays"
