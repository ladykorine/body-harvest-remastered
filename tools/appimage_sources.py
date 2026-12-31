"""Create the matching AppImage source kit without reading build or player data."""

from concurrent.futures import ThreadPoolExecutor
import hashlib
import io
from pathlib import Path
import tarfile
from urllib.request import urlopen

from appimage import ROOT, runtime_materials


def fetch(line):
    digest, name, url = line.split()
    if Path(name).is_absolute() or ".." in Path(name).parts or not url.startswith("https://"):
        raise ValueError(name)
    with urlopen(url, timeout=90) as response:
        data = response.read()
    if hashlib.sha256(data).hexdigest() != digest:
        raise ValueError(f"Source checksum mismatch for {name}")
    return name, data


def main():
    manifest = ROOT / "tools/appimage-sources.txt"
    files = {name: (ROOT / name).read_bytes() for name in runtime_materials()}
    files["README.md"] = b"See [docs/APPIMAGE.md](docs/APPIMAGE.md) for licenses and rebuild instructions.\n"
    with ThreadPoolExecutor(max_workers=4) as pool:
        for name, data in pool.map(fetch, manifest.read_text().splitlines()):
            if name in files:
                raise ValueError(f"Duplicate archive entry {name}")
            files[name] = data
    output = Path("AppImage-runtime-fedfad5-source.tar")
    with tarfile.open(output, "w", format=tarfile.USTAR_FORMAT) as archive:
        for name, data in sorted(files.items()):
            entry = tarfile.TarInfo("AppImage-runtime-fedfad5-source/" + name)
            entry.size = len(data)
            archive.addfile(entry, io.BytesIO(data))
    print(hashlib.sha256(output.read_bytes()).hexdigest(), output)


if __name__ == "__main__":
    main()
