"""Fetch the four source dependencies at the revisions used for 0.5."""
from pathlib import Path
from subprocess import check_output, run
from tempfile import TemporaryDirectory

LIB = Path(__file__).resolve().parents[1] / "lib"
PINS = {
    "N64ModernRuntime": ("N64Recomp/N64ModernRuntime", "cdf5abbd5026fef5c364c676e4667c45e42b6863"),
    "RT64": ("rt64/rt64", "5473732a822a4423b5696e7cb18fecc425a59875"),
    "RecompFrontend": ("N64Recomp/RecompFrontend", "2ddbfc8adcfe9ba26520441f14488861fdcefef7"),
    "bh-decomp": ("jaytheham/body-harvest-decompilation", "46006777ba1be9c5a5ec6e0742cfdceeae4f188a"),
}

def fetch(name, repo, rev):
    dest = LIB / name
    if dest.exists():
        if not (dest / ".git").is_dir() or check_output(
            ["git", "-C", dest, "rev-parse", "HEAD"], text=True
        ).strip() != rev:
            raise SystemExit(f"Unexpected checkout at {dest}. Move it aside before rebuilding.")
        return
    with TemporaryDirectory(dir=LIB) as tmp:
        clone = Path(tmp) / name
        def git(*args):
            run(["git", "-C", clone, *args], check=True)
        clone.mkdir()
        git("init", "-q")
        git("remote", "add", "origin", f"https://github.com/{repo}.git")
        git("fetch", "--depth=1", "origin", rev)
        git("checkout", "-q", "--detach", rev)
        # bh-decomp's unused tools/n64 gitlink lacks a .gitmodules entry.
        if name != "bh-decomp":
            git("submodule", "update", "--init", "--recursive", "--depth=1", "--jobs=4")
        clone.rename(dest)

if __name__ == "__main__":
    LIB.mkdir(exist_ok=True)
    for name, pin in PINS.items():
        fetch(name, *pin)
