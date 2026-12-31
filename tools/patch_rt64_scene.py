"""Apply the HD port's host-scene bridge and presentation controls to RT64.

The embedding application installs the callback; unclaimed scene commands are
no-ops. This patch is local to Body-Harvest-HD, not an upstream contribution.
Every edit is anchored and content-idempotent. Reapply after submodule updates.
"""
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent / "lib/RT64/src/hle"


def replace(source, old, new):
    if source.count(old) != 1:
        raise SystemExit(f"RT64 scene patch anchor changed: {old[:100]}")
    return source.replace(old, new, 1)


def patch(name, marker, transform):
    path = ROOT / name
    source = path.read_text()
    if marker in source:
        print(f"  {name}: HD patch already present")
        return
    result = transform(source)
    path.write_text(result)
    print(f"  {name}: applied HD patch")


def interpreter(source):
    source = replace(source, "namespace RT64 {", '''#include <atomic>
namespace RT64 { struct State; }
using PortSceneHook = void (*)(RT64::State*, uint32_t, uint32_t);
static std::atomic<PortSceneHook> portSceneHook{nullptr};
extern "C" void RT64_SetPortSceneHook(PortSceneHook hook) { portSceneHook.store(hook); }
namespace RT64 {''')
    anchor = "if ((extendedOpCode != 0) && (opCode == extendedOpCode)) {\n                extendedFunction(state, &dl);"
    return replace(source, anchor, '''if (dl->w0 == 0x00004844U || dl->w0 == 0x00004846U || dl->w0 == 0x00004847U || dl->w0 == 0x00004848U || dl->w0 == 0x00004849U) {
                if (auto hook = portSceneHook.load()) hook(state, dl->w0, dl->w1);
            }
            else ''' + anchor)


def presentation(source):
    source = "#include <atomic>\n#include <chrono>\n#include <cstdio>\n#include <cstdlib>\n" + source
    source = replace(source, "namespace RT64 {", '''static std::atomic_bool portVsync{false};
extern "C" void RT64_SetPortVsync(bool enabled) { portVsync.store(enabled); }
extern "C" bool RT64_GetPortVsync() {
    return portVsync.load() || std::getenv("BH_NO_HD_PRESENT_CONTROL") != nullptr;
}
namespace RT64 {''')
    anchor = "void PresentQueue::threadPresent(const Present &present, bool &swapChainValid) {"
    source = replace(source, anchor, anchor + '''
        // Mutate the swapchain only on its owner thread.
        ext.swapChain->setVsyncEnabled(RT64_GetPortVsync());''')
    source = replace(source, "if (presentWaitEnabled) {",
                     "if (presentWaitEnabled && ext.swapChain->isVsyncEnabled()) {")
    anchor = "presentProfiler.logAndRestart();"
    return replace(source, anchor, anchor + '''
                // Actual successful presents, not the requested frame rate.
                if (swapChainValid && std::getenv("BH_HD_PRESENT_STATS")) {
                    static auto begin = std::chrono::steady_clock::now();
                    static unsigned frames = 0;
                    ++frames;
                    const auto now = std::chrono::steady_clock::now();
                    const double seconds = std::chrono::duration<double>(now - begin).count();
                    if (seconds >= 5.0) {
                        std::fprintf(stderr, "[bh-hd] actual_present_fps=%.2f frames=%u seconds=%.3f vsync=%d target=%u\\n",
                            frames/seconds, frames, seconds, ext.swapChain->isVsyncEnabled(), targetRate);
                        frames = 0; begin = now;
                    }
                }''')


def workload(source):
    source = "#include <cstdlib>\n" + source
    source = replace(source, "namespace RT64 {", 'extern "C" bool RT64_GetPortVsync();\nnamespace RT64 {')
    source = replace(source,
        "if ((ext.sharedResources->swapChainRate > 0) && (workloadConfig.targetRate > ext.sharedResources->swapChainRate))",
        "if (RT64_GetPortVsync() && (ext.sharedResources->swapChainRate > 0) && (workloadConfig.targetRate > ext.sharedResources->swapChainRate))")
    anchor = "// Build the resolution scale vector from the configuration."
    return replace(source, anchor, '''// Explicit internal resolution for virtual-display benchmarks only.
        if (const char* height = std::getenv("BH_HD_RENDER_HEIGHT")) {
            const int requested = std::atoi(height);
            if (requested >= 240 && requested <= 2160) resolutionMultiplier = requested / 240.0f;
        }
        ''' + anchor)


patch("rt64_interpreter.cpp", "RT64_SetPortSceneHook", interpreter)
patch("rt64_present_queue.cpp", "RT64_SetPortVsync", presentation)
patch("rt64_workload_queue.cpp", "RT64_GetPortVsync", workload)


def static_matching(source):
    # A call with no requested transform, tile or look-at interpolation cannot
    # contribute a candidate. Omit it before the equal-hash Cartesian product.
    anchor = "            hashMap.emplace(hashFromCall(call, matrixIdHash),"
    return replace(source, anchor, """            // bh: skip immutable scenery matching
            static const bool oldMatching = std::getenv("BH_NO_HD_STATIC_MATCH") != nullptr;
            const uint32_t texgen = G_LIGHTING | G_TEXTURE_GEN;
            if (!oldMatching && !doTransformMatching && !doTileInterpolation &&
                (call.callDesc.geometryMode & texgen) != texgen) continue;
""" + anchor)

patch("rt64_game_frame.cpp", "bh: skip immutable scenery matching", static_matching)

# bh: panorama command, compatible with already-patched checkouts.
p = ROOT / "rt64_interpreter.cpp"
s = p.read_text()
if "dl->w0 == 0x00004848U" not in s:
    s = replace(s, "dl->w0 == 0x00004847U)", "dl->w0 == 0x00004847U || dl->w0 == 0x00004848U || dl->w0 == 0x00004849U)")
    p.write_text(s)

# Extend installations made before the HD model command was introduced.
p=ROOT / "rt64_interpreter.cpp"
s=p.read_text()
s=s.replace("dl->w0 == 0x00004848U)", "dl->w0 == 0x00004848U || dl->w0 == 0x00004849U)")
p.write_text(s)
