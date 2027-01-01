#!/usr/bin/env python3
"""Checks that a source folder or ZIP of the project contains no game data.

Usage: python3 scripts/check_package.py <folder|file.zip>
Exits with code 1 if anything suspicious is found.
"""
import hashlib
import os
import sys
import zipfile

FORBIDDEN_EXT = {
    ".bin", ".cue", ".iso", ".img", ".chd", ".pbp", ".ecm", ".ccd", ".sub", ".mdf", ".mds",
    ".trk", ".lsc", ".wve", ".av", ".psx", ".68", ".cnf", ".dat", ".exe_psx",
    ".mcd", ".mcr", ".srm", ".sav", ".rom", ".bios", ".nrs",
    ".png", ".bmp", ".jpg", ".jpeg", ".wav", ".mp4", ".avi", ".raw", ".vag",
}
FORBIDDEN_NAMES = {"slus_010.68", "system.cnf", "glbldata.psx", "dummy.dat"}
ALLOWED_BINARY = set()
PROJECT_IMAGES = {
    "packaging/icons/nrengine_headless.png": "a9756c2f0f8d8a9a767e41ae8c1cc70214d0edc7045bca39659acb72110a787b",
    "packaging/icons/nrlauncher.png": "804165717b8f43e5cc8612a5e22e7d888f2328c722af3dbd2ea5a068f2c50cfe",
    "packaging/icons/nrengine_headless.ico": "a4c3f10c09c8c0ad5a99ed1d771747aa0a577663e0db92794ffc17b71dcf179e",
    "packaging/icons/nrlauncher.ico": "f8db84b036987a7785cbb66344d4d0355faa1b2543a7c2fd0a7197fdc1e46b0f",
    # launcher captures (2026-12-23); the Advanced tab is left out: it shows
    # the folders and hardware of the machine that took them
    "docs/images/launcher-general.png": "500d8a582d821cb0fd273ddac7a1c7ef79cce9a9c01b025066a2128c4af51948",
    "docs/images/launcher-graphics.png": "63050b359bd92681d093a2dc63c97390652086cefe02387a164d0d0b32dd4031",
    "docs/images/launcher-effects.png": "8ef9a3dbc5aa8a5c9025610f7e5ba3e58ee20b547f6a2d09f9b1a8ec8f73bb4e",
    "docs/images/launcher-audio.png": "769a6f9bfe8813cb9fa2c557afa3796ccbdc9f6e6dae7c2f7cc5f7a0333daeaf",
    "docs/images/launcher-scene-3d.png": "d7ac12beb323270c6a3b20279685bf282f93e78478fc67ea5042997830aa5cf6",
    "docs/images/launcher-scene.png": "225439f717635273ef7350b0feae6b1bc15b362c8faae830c7e929d32dfa78b7",
    "docs/images/launcher-tips.png": "2f7d916ab108e695512cfcb7b81587cbc4f90586d010079c3c3264acfbb198a3",
    "docs/images/launcher-controls.png": "c1f7a057d0787c1e8700b1fa916f438d2c1f3acbe795ce64d16c7c628c33e8cf",
    # synthetic CD made by tests/data/gen_chd_synth.py (no game data)
    "tests/data/chd_synth.chd": "9cef2e3342c70b23a332eec1e533ab1aa0fa8776370ab00a209359c8b2615311",
}
MAX_TEXT = 512 * 1024
# a translation of the game's texts needs the permission of who owns them
# (docs/LEGAL.md, "Translations of the game"): only samples of a few lines
MAX_TRANSLATED = 20


def is_text(data):
    if b"\0" in data:
        return False
    try:
        data.decode("utf-8")
        return True
    except UnicodeDecodeError:
        return False


def check(name, data, problems):
    low = name.lower().replace("\\", "/")
    base = low.rsplit("/", 1)[-1]
    ext = os.path.splitext(base)[1]
    for path, digest in PROJECT_IMAGES.items():
        if low == path or low.endswith("/" + path):
            if hashlib.sha256(data).hexdigest() == digest:
                return
            problems.append(f"{name}: project image changed; review it and update its SHA-256 in check_package.py")
            return
    if base.startswith("scph"):
        problems.append(f"{name}: PlayStation BIOS file name (never distributed; the engine needs none)")
    if base in FORBIDDEN_NAMES:
        problems.append(f"{name}: file name of the game disc")
    if ext in FORBIDDEN_EXT:
        problems.append(f"{name}: forbidden extension ({ext})")
    if data[:8] == b"PS-X EXE":
        problems.append(f"{name}: PlayStation executable")
    if b"CD001" in data[:0x9400] and len(data) > 0x8000 and data[0x8001:0x8006] == b"CD001":
        problems.append(f"{name}: ISO9660 image")
    if data[:12] == bytes([0] + [0xFF] * 10 + [0]):
        problems.append(f"{name}: raw CD sector")
    if "/language/" in "/" + low and base == "text.txt" and is_text(data):
        lines = [s.strip() for s in data.decode("utf-8").splitlines()]
        n = sum(1 for s in lines if "=" in s and (s[0].isdigit() or s[0] == '"'))
        if n > MAX_TRANSLATED:
            problems.append(f"{name}: translation of the game's texts ({n} entries; a sample has at most {MAX_TRANSLATED})")
    if not is_text(data) and base not in ALLOWED_BINARY:
        problems.append(f"{name}: binary file ({len(data)} bytes)")
    elif len(data) > MAX_TEXT:
        problems.append(f"{name}: text file too large ({len(data)} bytes)")


def main():
    if len(sys.argv) != 2:
        print(__doc__)
        return 2
    target = sys.argv[1]
    problems = []
    count = 0
    if zipfile.is_zipfile(target):
        with zipfile.ZipFile(target) as z:
            for info in z.infolist():
                if info.is_dir():
                    continue
                count += 1
                check(info.filename, z.read(info), problems)
    else:
        for root, dirs, files in os.walk(target):
            dirs[:] = [d for d in dirs if d not in (".git", "build", "build-win", "build-deb", "dist")]
            for f in files:
                path = os.path.join(root, f)
                count += 1
                with open(path, "rb") as fh:
                    check(os.path.relpath(path, target), fh.read(), problems)
    if problems:
        print("PROBLEMS FOUND:")
        for p in problems:
            print("  " + p)
        return 1
    print(f"OK: {count} files checked, no game data or binary file found.")
    return 0


if __name__ == "__main__":
    sys.exit(main())
