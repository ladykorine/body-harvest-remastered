"""Give RT64's L3DEX 1.x microcode entries a command set.

**Symptom:** pressing START on Body Harvest's intro crashes the Gfx thread:

    [bh] ACCESS_VIOLATION (0xC0000005) ... while reading address 0x2D204520003
    [bh] in function RT64::RDP::loadTLUTOperation + 0x337  (rt64_rdp.cpp:584)
    ...  RT64::GBI_RDP::fullSync <- RT64::Interpreter::processDisplayLists

Body Harvest draws with two microcodes, F3DEX 1.21 and L3DEX 1.21 (the line
variant). RT64's GBI database recognises "L3DEX 1.21" but registers it -- and
L3DEX 1.00 / 1.23 / 1.23 (Variant) -- as `GBIUCode::Unknown`, which the setup
switch has no case for (`assert(false)`, compiled out). Only the common RDP
handlers get installed, so G_VTX, G_DL, G_ENDDL, G_MTX have no handler: the
interpreter walks straight through the list and on through whatever follows it,
executing vertex and texture data as commands until one looks like a TLUT load
with a wild address.

L3DEX 1.x is F3DEX 1.x with a line primitive; the opcode numbering is F3DEX's.
The four entries get a distinct L3DEX command set based on F3DEX, with a real
0xB5 handler. The command packs two vertex indices and a width, not four quad
indices. The host expands each line to a near-plane-clipped ribbon, preserving
the original 1.5 + 0.5 * width pixel thickness. BH_NO_L3DEX_LINES=1 restores the
old quad shortcut for comparison. See src/hd_line_renderer.cpp.

Finding credited to 12feihu's BodyHarvest-PC-Port (docs/HANDOFF.md, "The Phase 12c
fix"), re-derived here from this port's crash and RT64's table.

Scripted and idempotent because it patches a submodule. Run from the repository
root:
    python tools/patch_rt64_l3dex.py
"""

import sys
from pathlib import Path

REPO = Path(__file__).resolve().parent.parent
TARGET = REPO / "lib" / "RT64" / "src" / "gbi" / "rt64_gbi.cpp"

NAMES = ["L3DEX 1.00", "L3DEX 1.21", "L3DEX 1.23", "L3DEX 1.23 (Variant)"]


def main() -> int:
    text = TARGET.read_text(encoding="utf-8")
    changed = 0
    for name in NAMES:
        quoted = f'"{name}",'
        lines = text.splitlines(keepends=True)
        hits = [i for i, l in enumerate(lines) if quoted in l and "GBIInstance" in l]
        if len(hits) != 1:
            print(f"  anchor for {name!r} found {len(hits)} times -- RT64 changed, re-check the table", file=sys.stderr)
            return 1
        line = lines[hits[0]]
        if "GBIUCode::L3DEX," in line:
            continue
        if "GBIUCode::Unknown," not in line and "GBIUCode::F3DEX," not in line:
            print(f"  {name!r} is neither Unknown nor F3DEX: {line.strip()}", file=sys.stderr)
            return 1
        lines[hits[0]] = line.replace("GBIUCode::Unknown,", "GBIUCode::L3DEX,  ", 1).replace("GBIUCode::F3DEX,", "GBIUCode::L3DEX,", 1).rstrip("\n") \
            + " // bh: tools/patch_rt64_l3dex.py\n"
        text = "".join(lines)
        changed += 1
    if changed:
        TARGET.write_text(text, encoding="utf-8", newline="")
        print(f"  rt64_gbi.cpp: {changed} L3DEX 1.x entries configured with line rendering")
    else:
        print("  rt64_gbi.cpp: L3DEX 1.x already configured with line rendering")
    header=TARGET.with_name("rt64_gbi.h")
    h=header.read_text()
    if "        L3DEX," not in h:
        assert h.count("        L3DEX2,")==1
        header.write_text(h.replace("        L3DEX2,","        L3DEX2,\n        L3DEX,"))
    source=TARGET.read_text()
    if "RT64_DrawPortLine" not in source:
        anchor="namespace RT64 {"
        assert source.count(anchor)==1
        source=source.replace(anchor,'#include <cstdlib>\nnamespace RT64 { struct State; }\nextern "C" void RT64_DrawPortLine(RT64::State*,unsigned,unsigned,unsigned);\n'+anchor,1)
        anchor="            case GBIUCode::F3DEX:"
        assert source.count(anchor)==1
        source=source.replace(anchor,'''            case GBIUCode::L3DEX:
                GBI_F3DEX::setup(&gbi);
                gbi.map[0xB5]=[](State* state,DisplayList** dl) {
                    static const bool off=std::getenv("BH_NO_L3DEX_LINES")!=nullptr;
                    if(off){GBI_F3DEX::quad(state,dl);return;}
                    RT64_DrawPortLine(state,(*dl)->p1(17,7),(*dl)->p1(9,7),(*dl)->p1(0,8));
                };
                break;
'''+anchor,1)
        TARGET.write_text(source)
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
