"""Package a local Linux x86-64 build. No ROM, profile or generated source is copied."""
import hashlib
import json
import os
from pathlib import Path
import shutil
import struct
import subprocess
import tempfile
import urllib.request

ROOT = Path(__file__).resolve().parents[1]
BUILD = Path(os.environ.get('BH_BUILD_DIR', 'build-hd'))
OUTPUT = ROOT / 'Body-Harvest-Remastered-x86-64.AppImage'
URL = 'https://github.com/AppImage/type2-runtime/releases/download/continuous/runtime-x86_64'
SHA256 = '617aa77314d57c8b8e4fae9c3f0b35af7b30d5529cb69e98f64f92510ed98a46'

def runtime():
    if os.getenv('BH_APPIMAGE_RUNTIME'):
        return Path(os.environ['BH_APPIMAGE_RUNTIME']).read_bytes()
    BUILD.mkdir(parents=True, exist_ok=True)
    cache = BUILD / 'runtime-x86_64'
    if cache.exists():
        data = cache.read_bytes()
    else:
        with urllib.request.urlopen(URL, timeout=60) as response:
            data = response.read()
    if hashlib.sha256(data).hexdigest() != SHA256:
        raise SystemExit('Runtime checksum changed. Supply a trusted type-2 runtime via BH_APPIMAGE_RUNTIME.')
    if not cache.exists():
        cache.write_bytes(data)
    return data

def copy(source, dest):
    dest.parent.mkdir(parents=True, exist_ok=True)
    shutil.copyfile(source, dest)

def runtime_materials():
    # Explicit inputs shared by the public Builder, local game and source kit.
    yield 'LICENSE'
    yield 'licenses/body-harvest-recomp.txt'
    yield 'docs/APPIMAGE.md'
    yield 'tools/appimage-sources.txt'
    for component in ('type2-runtime', 'runtime-c', 'libfuse-LICENSE', 'libfuse-AUTHORS',
                      'libfuse-GPL2', 'libfuse-LGPL2', 'squashfuse', 'musl', 'zstd',
                      'zlib', 'mimalloc'):
        yield f'licenses/appimage/{component}.txt'

def copy_runtime_materials(app):
    for name in runtime_materials():
        copy(ROOT / name, app / name)

def populate(app):
    exe = app / 'body-harvest-hd'
    subprocess.run(['strip', '--strip-unneeded', '-o', exe, BUILD / exe.name], check=True)
    exe.chmod(0o755)
    # Geometry and poses are compiled in. Only RT64 manifests and texture tiles are loaded.
    for name in ('adam', 'daisy'):
        pack = Path('assets') / name / 'hd'
        manifest = pack / 'rt64.json'
        copy(manifest, app / manifest)
        for tex in json.loads(manifest.read_text())['textures']:
            name = tex['path']
            if Path(name).name != name or not name.endswith('.png'):
                raise ValueError(name)
            copy(pack / name, app / pack / name)
    for item in ('daisy/adam-portrait.ci8', 'audio/female-scream.vadpcm', 'recomp.rcss',
                 'promptfont/promptfont.ttf', 'promptfont/LICENSE.txt'):
        copy(Path('assets') / item, app / 'assets' / item)
    for icon in Path('assets/icons').glob('*.svg'):
        copy(icon, app / icon)
    for font in ('LatoLatin-Regular', 'LatoLatin-Bold', 'LatoLatin-Italic', 'NotoEmoji-Regular'):
        path = Path('assets') / (font + '.ttf')
        copy(BUILD / path, app / path)
    for line in Path('tools/third_party_licenses.txt').read_text().splitlines():
        if line and not line.startswith('#'):
            target, source = line.split('\t')
            copy(source, app / 'licenses' / target)
    copy_runtime_materials(app)
    copy('THIRD_PARTY_NOTICES.md', app / 'THIRD_PARTY_NOTICES.md')
    desktop(app)

def desktop(app, builder=False):
    # Use the existing PNG embedded in the project icon.
    ico = Path('assets/AppIcon.ico').read_bytes()
    images = []
    for i in range(struct.unpack_from('<H', ico, 4)[0]):
        width, size, start = struct.unpack_from('<B7xII', ico, 6 + i*16)
        if ico[start:start+4] == b'\x89PNG':
            images.append((width or 256, ico[start:start+size]))
    (app / 'body-harvest.png').write_bytes(max(images)[1])
    (app / '.DirIcon').symlink_to('body-harvest.png')
    (app / 'body-harvest.desktop').write_text("""[Desktop Entry]
Type=Application
Name=Body Harvest Remastered
Exec=AppRun
Icon=body-harvest
Categories=Game;ActionGame;
Terminal=false
""")
    if builder:
        file = app / "body-harvest.desktop"
        file.write_text(file.read_text().replace("Name=Body Harvest Remastered", "Name=Body Harvest Remastered Builder"))
        return
    launcher = app / 'AppRun'
    launcher.write_text("""#!/bin/sh
set -eu
base=$(dirname -- "$APPIMAGE")
export XDG_DATA_HOME="${BH_DAISY_DATA_HOME:-$base/.daisy-user-data}"
if [ "$#" -eq 0 ] && [ -f "$base/rom.z64" ]; then
    set -- "$base/rom.z64"
fi
exec "$APPDIR/body-harvest-hd" "$@"
""")
    launcher.chmod(0o755)

def main():
    os.chdir(ROOT)
    if os.uname().machine != 'x86_64':
        raise SystemExit('This package requires Linux x86-64.')
    data = runtime()
    if data[8:11] != b'AI\x02':
        raise SystemExit('Expected a type-2 AppImage runtime.')
    with tempfile.TemporaryDirectory(dir=BUILD) as tmp:
        app = Path(tmp) / 'AppDir'
        app.mkdir()
        populate(app)
        fs = Path(tmp) / 'payload'
        subprocess.run(['mksquashfs', app, fs, '-noappend', '-all-root', '-comp', 'zstd', '-Xcompression-level', '18',
                        '-no-progress', '-processors', '4'], check=True)
        out = Path(tmp) / OUTPUT.name
        out.write_bytes(data + fs.read_bytes())
        out.chmod(0o755)
        subprocess.run([out.resolve(), '--appimage-extract-and-run', '--version'], check=True)
        shutil.move(out, OUTPUT)
    print(OUTPUT)

if __name__ == '__main__':
    main()
