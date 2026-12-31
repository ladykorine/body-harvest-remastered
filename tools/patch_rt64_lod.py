"""Make RT64's depth-branch LOD override switchable by the port, atomically.

The frontend otherwise forces every depth branch permanently. Keep upstream's
behaviour until the port sets an override. No texture mipmapping is changed.
"""
from pathlib import Path

path = Path(__file__).resolve().parent.parent / "lib/RT64/src/hle/rt64_rsp.cpp"
source = path.read_text()
marker = "RT64_SetPortDisableLOD"
if marker in source:
    print(f"  {path.name}: port LOD option already patched")
else:
    declaration = '''#include <atomic>

// -1 preserves the embedding application's default until the port opts in.
static std::atomic<int> portDisableLOD{-1};
extern "C" void RT64_SetPortDisableLOD(bool enabled) {
    portDisableLOD.store(enabled ? 1 : 0, std::memory_order_relaxed);
}

namespace RT64 {'''
    old = "const bool forceBranch = state->ext.enhancementConfig->f3dex.forceBranch || extended.forceBranch;"
    new = '''const int portLOD = portDisableLOD.load(std::memory_order_relaxed);
        const bool forceBranch = (portLOD < 0 ? state->ext.enhancementConfig->f3dex.forceBranch : portLOD != 0) || extended.forceBranch;'''
    if source.count(old) != 2 or "namespace RT64 {" not in source:
        raise SystemExit("RT64 LOD patch anchors changed; inspect upstream before applying")
    source = source.replace("namespace RT64 {", declaration, 1).replace(old, new)
    path.write_text(source)
    print(f"  {path.name}: added port LOD option")
