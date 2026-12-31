"""Linux launcher for local recompilation. Only VERSION is read by the update check."""

import argparse
import hashlib
import os
from pathlib import Path
import re
import shutil
import subprocess
import sys
import tempfile
import urllib.request

ROOT = Path(__file__).resolve().parents[1]
REPO = "ladykorine/body-harvest-remastered"
GAME = "Body-Harvest-Remastered-x86-64.AppImage"
TITLE = "Body Harvest Remastered Builder"
VERSION = (ROOT / "VERSION").read_text().strip()
SHA1 = "bbb6666f5014a473747ee4145f036d9fb25d7348"


def version(text):
    if not re.fullmatch(r"[0-9]{1,6}\.[0-9]{1,6}\.[0-9]{1,6}", text):
        raise ValueError("Invalid VERSION")
    return tuple(map(int, text.split(".")))


def check_updates():
    try:
        url = f"https://raw.githubusercontent.com/{REPO}/main/VERSION"
        with urllib.request.urlopen(url, timeout=5) as response:
            remote = response.read(64).decode("ascii").strip()
        if version(remote) > version(VERSION):
            return (
                True,
                f"Version {remote} available. Get the new builder at https://github.com/{REPO}/releases/latest.",
            )
        return False, f"Builder {VERSION} is up to date."
    except (OSError, ValueError) as error:
        return False, f"Update check unavailable ({error}). Local version {VERSION}."


def valid(path):
    return (
        path.is_file()
        and path.stat().st_size == 12582912
        and hashlib.sha1(path.read_bytes()).hexdigest() == SHA1
    )


def dialog(kind, text):
    return (
        subprocess.run(
            [
                "zenity",
                f"--{kind}",
                f"--title={TITLE}",
                "--no-markup",
                "--width=450",
                f"--text={text}",
            ]
        ).returncode
        == 0
    )


def environment():
    env = os.environ.copy()
    for key in (
        "APPIMAGE",
        "APPDIR",
        "OWD",
        "ARGV0",
        "BH_BUILD_DIR",
        "BH_DECOMP_WORKDIR",
        "BH_APPIMAGE_RUNTIME",
    ):
        env.pop(key, None)
    local = Path.home() / ".local/bin/python3.12"
    if "BH_PYTHON" not in env:
        env["BH_PYTHON"] = (
            str(local)
            if local.is_file()
            else (shutil.which("python3.12") or sys.executable)
        )
    env.setdefault("BH_JOBS", str(min(os.cpu_count() or 2, 8)))
    env["GIT_TERMINAL_PROMPT"] = "0"
    return env


def build(rom, folder, gui):
    target = folder / GAME
    adjacent = folder / "rom.z64"
    if not valid(rom):
        raise ValueError(
            "Select a big-endian Body Harvest (USA) .z64 with the SHA-1 listed in the README."
        )
    if os.path.lexists(adjacent) and not valid(adjacent):
        raise ValueError(
            "A different rom.z64 is already here. Move it aside or choose another output folder."
        )
    env = environment()
    needed = "git cmake ninja make rsync strip mksquashfs pkg-config mips-linux-gnu-as mips-linux-gnu-ld mips-linux-gnu-objcopy mips-linux-gnu-readelf"
    missing = [tool for tool in needed.split() if not shutil.which(tool)]
    if missing:
        raise ValueError(
            "Install the build dependencies in the README. Missing "
            + ", ".join(missing)
        )
    if (
        gui
        and target.exists()
        and not dialog(
            "question",
            f"Rebuild and replace {target.name}? Your saves and settings will stay in place.",
        )
    ):
        return
    cache = (
        Path(os.getenv("XDG_CACHE_HOME") or Path.home() / ".cache")
        / "body-harvest-builder"
    )
    cache.mkdir(mode=0o700, parents=True, exist_ok=True)
    # Build tools require a writable executable directory without spaces.
    if any(c.isspace() for c in str(cache)):
        cache = Path("/var/tmp")
    with tempfile.TemporaryDirectory(prefix="bh-", dir=cache) as tmp:
        tree = Path(tmp) / "source"
        for line in (ROOT / "tools/builder-files.txt").read_text().splitlines():
            dst = tree / line
            dst.parent.mkdir(parents=True, exist_ok=True)
            shutil.copyfile(ROOT / line, dst)
        if "APPIMAGE" in os.environ:
            image = Path(os.environ["APPIMAGE"])
            size = int(subprocess.check_output([image, "--appimage-offset"]))
            runtime = tree / "runtime"
            with image.open("rb") as f:
                runtime.write_bytes(f.read(size))
            env["BH_APPIMAGE_RUNTIME"] = str(runtime)
        shutil.copyfile(rom, tree / "rom.z64")
        progress = None
        if gui:
            progress = subprocess.Popen(
                [
                    "zenity",
                    "--progress",
                    "--pulsate",
                    "--auto-close",
                    "--no-cancel",
                    f"--title={TITLE}",
                    "--text=Preparing build…",
                    "--width=440",
                ],
                stdin=subprocess.PIPE,
                text=True,
            )
        log = Path(tmp) / "build.log"
        try:
            with log.open("w") as output:
                proc = subprocess.Popen(
                    ["bash", "tools/build_linux.sh", "rom.z64"],
                    env=env,
                    cwd=tree,
                    stdout=subprocess.PIPE,
                    stderr=subprocess.STDOUT,
                    text=True,
                    errors="replace",
                )
                for line in proc.stdout:
                    output.write(line)
                    if not gui:
                        print(line, end="", flush=True)
                    if progress and line.startswith(("==", "[1/", "Built:")):
                        try:
                            print(
                                "# " + line.strip("= \n"),
                                file=progress.stdin,
                                flush=True,
                            )
                        except BrokenPipeError:
                            pass
                if proc.wait():
                    saved = folder / "Body-Harvest-Builder.log"
                    with tempfile.NamedTemporaryFile(
                        dir=folder, delete=False
                    ) as log_file:
                        output.flush()
                        with log.open("rb") as f:
                            shutil.copyfileobj(f, log_file)
                    os.replace(log_file.name, saved)
                    raise ValueError(f"Build failed. See the local log at {saved}")
        finally:
            if progress:
                try:
                    progress.stdin.close()
                except BrokenPipeError:
                    pass
                progress.wait()
        with tempfile.TemporaryDirectory(dir=folder) as stage:
            ready = Path(stage) / GAME
            shutil.copyfile(tree / GAME, ready)
            ready.chmod(0o755)
            if not os.path.lexists(adjacent):
                copy = Path(stage) / "rom.z64"
                shutil.copyfile(tree / "rom.z64", copy)
                copy.chmod(0o600)
                os.link(copy, adjacent)
            os.replace(ready, target)
        message = f"Ready to play\n{target}\nKeep rom.z64 beside the game."
        print(message)
        if gui:
            dialog("info", message)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("rom", nargs="?", type=Path)
    parser.add_argument("--output-dir", type=Path)
    parser.add_argument("--version", action="version", version=VERSION)
    mode = parser.add_mutually_exclusive_group()
    mode.add_argument("--check-updates", action="store_true")
    mode.add_argument(
        "--offline",
        action="store_true",
        help="Skip the version check. Build dependencies may still need internet.",
    )
    parser.add_argument("--cli", action="store_true", help="Disable desktop dialogs")
    args = parser.parse_args()
    gui = bool(
        not args.cli
        and not args.rom
        and not args.check_updates
        and shutil.which("zenity")
        and (os.getenv("DISPLAY") or os.getenv("WAYLAND_DISPLAY"))
    )
    try:
        if not args.offline:
            update, message = check_updates()
            print(message, flush=True)
            if args.check_updates:
                return
            if (
                update
                and gui
                and not dialog(
                    "question", message + "\n\nContinue with the current version?"
                )
            ):
                return
        folder = (
            args.output_dir or Path(os.getenv("APPIMAGE", ROOT / "builder")).parent
        ).resolve()
        rom = args.rom or folder / "rom.z64"
        if gui and not valid(rom):
            choice = subprocess.run(
                [
                    "zenity",
                    "--file-selection",
                    "--title=Choose Body Harvest (USA)",
                    "--file-filter=*.z64 *.Z64",
                ],
                capture_output=True,
                text=True,
            )
            if choice.returncode:
                return
            rom = Path(choice.stdout.rstrip("\n"))
        folder.mkdir(parents=True, exist_ok=True)
        build(rom, folder, gui)
    except (OSError, ValueError, subprocess.CalledProcessError) as error:
        if gui:
            dialog("error", str(error))
        raise SystemExit(str(error)) from None


if __name__ == "__main__":
    main()
