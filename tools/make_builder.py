"""Pack only reviewed build inputs. No game executable, generated code or dump."""

import argparse
import hashlib
import os
from pathlib import Path
import shutil
import subprocess
import tempfile
from appimage import ROOT, SHA256, runtime, desktop, copy

OUTPUT = ROOT / "Body-Harvest-Builder-x86-64.AppImage"


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument(
        "--binutils",
        type=Path,
        help="Use the four MIPS tools from an existing binutils installation",
    )
    parser.add_argument(
        "--release",
        action="store_true",
        help="Build the four MIPS tools and bundle them with the project inputs",
    )
    args = parser.parse_args()
    if args.release and args.binutils:
        parser.error("Release builds compile their own MIPS binutils")
    os.chdir(ROOT)
    if args.release:
        if subprocess.check_output(["git", "status", "--porcelain", "--untracked-files=no"]):
            raise SystemExit("Check out the clean release commit first.")
    data = runtime()
    if args.release and hashlib.sha256(data).hexdigest() != SHA256:
        raise SystemExit("Release runtime does not match its source kit.")
    if data[8:11] != b"AI\x02":
        raise SystemExit("Expected a type-2 x86-64 AppImage runtime.")
    with tempfile.TemporaryDirectory(dir=ROOT) as tmp:
        app = Path(tmp) / "AppDir"
        app.mkdir()
        desktop(app, True)
        if args.release:
            args.binutils = Path(tmp) / "mips"
            subprocess.run(
                ["bash", ROOT / "tools/build_builder_binutils.sh", args.binutils], check=True
            )
        inputs = Path("tools/builder-files.txt").read_text().splitlines()
        for name in inputs:
            path = Path(name)
            if (
                path.is_absolute()
                or (ROOT / path).resolve() != ROOT / path
                or ".." in path.parts
            ):
                raise ValueError(name)
            copy(path, app / "source" / path)
        if args.binutils:
            (app / "bin").mkdir()
            for name in ("as", "ld", "objcopy", "readelf"):
                name = "mips-linux-gnu-" + name
                shutil.copy(args.binutils / name, app / "bin" / name)
        launcher = app / "AppRun"
        launcher.write_text("""#!/bin/sh
set -eu
export PATH="$APPDIR/bin:$PATH"
exec python3 -B "$APPDIR/source/tools/builder.py" "$@"
""")
        launcher.chmod(0o755)
        fs = Path(tmp) / "payload"
        subprocess.run(
            [
                "mksquashfs",
                app,
                fs,
                "-noappend",
                "-all-root",
                "-comp",
                "zstd",
                "-no-progress",
                "-processors",
                "4",
            ],
            check=True,
        )
        out = Path(tmp) / OUTPUT.name
        out.write_bytes(data + fs.read_bytes())
        out.chmod(0o755)
        subprocess.run(
            [out.resolve(), "--appimage-extract-and-run", "--version"], check=True
        )
        os.replace(out, OUTPUT)
    print(OUTPUT)


if __name__ == "__main__":
    main()
