#!/usr/bin/env python3
"""Puts Hytale Horizon beside Hytale, or takes it away again. Hytale must be closed.

The game's libSDL3.so is kept as libSDL3.horizon-original.so and the mod takes its place. Everything
else of the mod lives in Client/.horizon, with the settings and the terrain you have seen."""
import argparse
import hashlib
import os
import re
import shutil
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
BUILT, PART = ROOT / 'build/libhorizon.so', ROOT / 'build/framegen'  # PART: frame generation and Reflex
LIBRARY, ORIGINAL, FOLDER = 'libSDL3.so', 'libSDL3.horizon-original.so', '.horizon'
GENERATOR = 'horizon-framegen.so'
MARKER = b'HYTALE_HORIZON_PROXY_V1'
OTHERS = {b'AURORA_SDL_PROXY_V1': 'Aurora Shaders'}
FLATPAK = 'com.hypixel.HytaleLauncher'
PLACES = ('.var/app/com.hypixel.HytaleLauncher/data/Hytale', '.local/share/Hytale')


def client_folder(given):
    if given:
        found = [given.expanduser().resolve()]
    else:
        found = [Path.home() / place / 'install/release/package/game/latest/Client' for place in PLACES]
    for folder in found:
        if (folder / 'HytaleClient').is_file() and (folder / LIBRARY).is_file():
            return folder
    raise SystemExit('Hytale was not found. Give its folder with --client /path/to/Client')


def running(client):
    for process in Path('/proc').glob('[0-9]*'):
        try:
            if os.path.samefile(process / 'exe', client / 'HytaleClient') or \
                    str(client / 'HytaleClient').encode() in (process / 'cmdline').read_bytes().split(b'\0'):
                return True
        except OSError:
            pass
    return False


def replace(source, target):
    fresh = target.with_name(target.name + '.horizon-new')
    shutil.copy2(source, fresh)
    os.replace(fresh, target)


def is_mod(path):
    return path.is_file() and MARKER in path.read_bytes()


def is_games(path):
    """Mods in the place of SDL name the file they keep the game's own in."""
    return path.is_file() and not re.search(rb'libSDL3\.[\w-]+-original\.', path.read_bytes())


def digest(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def loads(client, original, part):
    """Asks the loader the game will use, before the game's folder is touched."""
    stage = ROOT / 'build/check'
    shutil.rmtree(stage, ignore_errors=True)
    stage.mkdir(parents=True)
    shutil.copy2(BUILT, stage / LIBRARY)
    shutil.copy2(original, stage / ORIGINAL)
    names = [LIBRARY]
    if part:
        shutil.copy2(PART / GENERATOR, stage / GENERATOR)
        names.append(GENERATOR)
    check = 'for l in /lib64/ld-linux-x86-64.so.2 /lib/x86_64-linux-gnu/ld-linux-x86-64.so.2 /usr/lib/x86_64-linux-gnu/' \
            'ld-linux-x86-64.so.2; do [ -x $l ] || continue; for f; do $l --list "$f" || exit 1; done; exit 0; done; exit 1'
    command = ['sh', '-c', check, 'sh', *(str(stage / name) for name in names)]
    if FLATPAK in client.parts:
        command = ['flatpak', 'run', '--command=sh', '--env=LC_ALL=C', f'--filesystem={stage}:ro', FLATPAK, *command[1:]]
    result = subprocess.run(command, capture_output=True, text=True, timeout=60)
    shutil.rmtree(stage)
    if result.returncode or re.search('not found', result.stdout + result.stderr):
        raise SystemExit('The game could not load the mod, nothing was changed:\n' + result.stdout + result.stderr)


def wants_part(folder, wanted):
    """The choice given, or the one made before, or an answer. Left out unless someone asks for it."""
    if wanted is not None:
        return wanted
    if (folder / 'framegen').is_dir() or (folder / 'files/dlss').is_dir():  # where earlier versions had it
        return True
    if not sys.stdin.isatty() or folder.is_dir():
        return False
    print('NVIDIA frame generation and Reflex can be added. They need a GeForce RTX card, download files\n'
          "of NVIDIA with their own license, and take about 10 MB. Distant terrain works without them.")
    return input('Add them? [y/N] ').strip().lower() in ('y', 'yes', 'o', 'oui')


def copy_folder(source, target):
    fresh = target.with_name(target.name + '.new')
    shutil.rmtree(fresh, ignore_errors=True)
    shutil.copytree(source, fresh, ignore=shutil.ignore_patterns('*.log'))
    shutil.rmtree(target, ignore_errors=True)
    fresh.rename(target)


def install(client, terrain, wanted):
    library, original, folder = client / LIBRARY, client / ORIGINAL, client / FOLDER
    content = library.read_bytes()
    for marker, name in OTHERS.items():
        if marker in content:
            raise SystemExit(f'{name} is installed. Both need the same place: uninstall it first, nothing was changed.')
    part = wants_part(folder, wanted)
    if not BUILT.is_file() or (part and not (PART / GENERATOR).is_file()):
        subprocess.run([ROOT / 'build.sh', *(['--frame-generation'] if part else [])], check=True)
    source = original if is_mod(library) else library
    if source is library and not is_games(source):
        raise SystemExit("libSDL3.so is not the game's own file but that of another mod: remove that mod first, nothing was changed.")
    if not is_games(source):
        raise SystemExit("The game's own libSDL3.so is missing: repair Hytale in its launcher first")
    loads(client, source, part)
    folder.mkdir(exist_ok=True)
    copy_folder(ROOT / 'files', folder / 'files')
    addon = ROOT / 'build/addon/Horizon-LandAhead.jar'
    if addon.is_file():  # built by addon/build.sh: land ahead in solo worlds
        (folder / 'files/addon').mkdir()
        shutil.copy2(addon, folder / 'files/addon')
    if part:
        copy_folder(PART, folder / 'framegen')
    else:
        shutil.rmtree(folder / 'framegen', ignore_errors=True)
    if terrain:
        for world in sorted(terrain.iterdir()):
            target = folder / 'horizons' / world.name
            if world.is_dir() and not target.exists():
                partial = target.with_name('.copy')
                shutil.rmtree(partial, ignore_errors=True)
                shutil.copytree(world, partial)
                partial.rename(target)
                print('Terrain copied:', world.name)
    if source is library:
        replace(library, original)
    replace(BUILT, library)
    print(f'Hytale Horizon is installed in {client}\nStart Hytale as usual. Home (Début) opens the menu.\n'
          'After an update of the game, run this again.\n'
          f'Frame generation and Reflex: {"installed" if part else "left out, add them with --frame-generation"}.')


def uninstall(client):
    library, original = client / LIBRARY, client / ORIGINAL
    if is_mod(library):
        if not is_games(original):
            raise SystemExit("The game's own libSDL3.so is missing: repair Hytale in its launcher")
        replace(original, library)
        if digest(original) != digest(library):
            raise SystemExit('The copy went wrong; the original is still in ' + str(original))
    elif not is_games(library):  # it may pass on to Horizon
        raise SystemExit("libSDL3.so is not the game's own file but that of another mod: remove that mod first, nothing was changed.")
    original.unlink(missing_ok=True)
    print(f'Hytale Horizon is removed. Settings and terrain are kept in {client / FOLDER}')


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--client', type=Path, help="Hytale's Client folder")
    parser.add_argument('--uninstall', action='store_true')
    parser.add_argument('--terrain', type=Path, help='a folder of saved terrain to copy, one folder for each world')
    parser.add_argument('--frame-generation', action=argparse.BooleanOptionalAction,
                        help='NVIDIA frame generation and Reflex, for GeForce RTX cards; the earlier choice is kept')
    args = parser.parse_args()
    client = client_folder(args.client)
    if running(client):
        raise SystemExit('Close Hytale first.')
    uninstall(client) if args.uninstall else install(client, args.terrain, args.frame_generation)


if __name__ == '__main__':
    sys.exit(main())
