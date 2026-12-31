"""Supply robin_hood's explicit integer header with current C++ libraries.

The pinned RmlUi header uses uint64_t without including <cstdint>. Newer
standard library headers no longer supply that include indirectly.
"""
from pathlib import Path

TARGET = Path(__file__).resolve().parent.parent / "lib/RecompFrontend/recompui/lib/RmlUi/Include/RmlUi/Core/Containers/robin_hood.h"


def main():
    text = TARGET.read_text(encoding="utf-8")
    if "#include <cstdint>" in text:
        print("  robin_hood.h already patched")
        return
    anchor = "#include <algorithm>"
    if anchor not in text:
        raise SystemExit(f"anchor missing in {TARGET}; review the upstream update")
    TARGET.write_text(text.replace(anchor, anchor + "\n#include <cstdint>", 1), encoding="utf-8")
    print("  robin_hood.h patched")


if __name__ == "__main__":
    main()
