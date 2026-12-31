#include "bh/frame_stats.h"
// Optional picture changes for the USA cartridge. Wrappers call the original
// routines; temporary render state never changes simulation/activation ranges.
#include "bh/video_options.h"
#include "bh/indoor_controls.h"
#include "bh/sky.h"
#include "bh/cheats.h"
#include "bh/daisy.h"
#include "bh/hd_scene.h"
#include "rt64_extended_gbi.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <atomic>
#include <bit>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

#include "recomp.h"
#include "librecomp/overlays.hpp"

extern "C" {
void RT64_SetPortDisableLOD(bool);
void func_8010065C_10F60C(uint8_t*, recomp_context*);
void func_80101C14_110BC4(uint8_t*, recomp_context*);
void func_800B93AC_C835C(uint8_t*, recomp_context*);
void func_801365E0_145590(uint8_t*, recomp_context*);
void func_8012D700_13C6B0(uint8_t*, recomp_context*);
void func_800A70B8_B6068(uint8_t*, recomp_context*);
void func_800BD360_CC310(uint8_t*, recomp_context*);
void func_8007C044_8AFF4(uint8_t*, recomp_context*);
void func_80133C9C_142C4C(uint8_t*, recomp_context*);
void func_80126268_135218(uint8_t*, recomp_context*);
void func_800B84D0_C7480(uint8_t*, recomp_context*);
void guPerspective(uint8_t*, recomp_context*);
void func_80071228_801D8(uint8_t*, recomp_context*);
void func_80070FB8_7FF68(uint8_t*, recomp_context*);
void func_800B9DB8_C8D68(uint8_t*, recomp_context*);
void func_800B9AC8_C8A78(uint8_t*, recomp_context*);
void func_800B4050_C3000(uint8_t*, recomp_context*);
void func_800B9228_C81D8(uint8_t*, recomp_context*);
void func_800B960C_C85BC(uint8_t*, recomp_context*);
void func_80118774_127724(uint8_t*, recomp_context*);
void func_80118670_127620(uint8_t*, recomp_context*);
void func_80115F20_124ED0(uint8_t*, recomp_context*);
void func_800039D0_45D0(uint8_t*, recomp_context*);
void func_8000F368_FF68(uint8_t*, recomp_context*);
void func_800BA5B0_C9560(uint8_t*, recomp_context*);
void func_800BA52C_C94DC(uint8_t*, recomp_context*);
void func_8007764C_865FC(uint8_t*, recomp_context*);
void func_80076A10_859C0(uint8_t*, recomp_context*);
void func_800BB5E0_CA590(uint8_t*, recomp_context*);
void func_800BB3D0_CA380(uint8_t*, recomp_context*);
}

namespace bh::video {
namespace {
constexpr double kTau = 6.283185307179586;
constexpr uint32_t kCamera = 0x80160080;
constexpr uint32_t kScratch = 0x807C0000, kStack = 0x807CFFE0;
std::atomic_bool disable_lod{true}, shoulder_camera{true};
std::atomic<double> distance_scale{8.0}, object_scale{0.0};
bool outside = false, drawing_world = false, extra_terrain = false;
bool drawing_water = false, drawing_shields = false, drawing_objects=false, drawing_gates=false;
bool extra_actors=false;
// Sign drawing also registers interaction boxes in a 25-entry gameplay pool.
// Preserve the original visibility decision for those boxes independently of
// the extended visual decision; far signs must never evict nearby doors.
bool drawing_signs=false, native_sign_visible=false;
std::array<int,4> sign_bounds{}; // min/max X, min/max Z
double frame_distance = 1.0;
double world_near = 15.0, world_far = 1280.0, extended_far = 1280.0;

gpr addr(uint32_t p) { return static_cast<int32_t>(p); }
bool env_flag(const char* name) {
    const char* v = std::getenv(name);
    return v && *v && *v != '0';
}
bool trace() { static bool v = env_flag("BH_VIDEO_TRACE"); return v; }
float read_float(uint8_t* rdram, uint32_t p) {
    return std::bit_cast<float>(MEM_W(0, addr(p)));
}
void write_float(uint8_t* rdram, uint32_t p, float v) {
    MEM_W(0, addr(p)) = std::bit_cast<int32_t>(v);
}
bool high_detail() {
    static bool off = env_flag("BH_NO_LOD_OVERRIDE");
    return disable_lod.load(std::memory_order_relaxed) && !off;
}
double view_distance() {
    static bool off = env_flag("BH_NO_DRAW_DISTANCE");
    return off ? 1.0 : std::min(distance_scale.load(std::memory_order_relaxed), bh::hd::enabled() ? 32.0 : 2.0);
}

double object_distance() {
    return bh::hd::enabled() && !env_flag("BH_NO_HD_OBJECTS") ? object_scale.load(std::memory_order_relaxed) : 1.0;
}
bool object_in_range(int x,int z,int cx,int cz,int radius) {
    const double scale=object_distance();
    return scale==0 || std::hypot(double(x)-cx,double(z)-cz) < 4000*scale+radius;
}
// Only entered by draw passes. Gameplay/particle spawning calls retain the
// cartridge test, including its angle and 4000-unit activation heuristics.
bool object_room(uint8_t* rdram);
void object_cull(uint8_t* rdram,recomp_context* ctx) {
    if (!drawing_objects) {func_800B93AC_C835C(rdram,ctx);return;}
    const int x=int16_t(ctx->r4),z=int16_t(ctx->r5),radius=uint16_t(ctx->r6);
    const int cx=int16_t(ctx->r7),cz=int16_t(MEM_W(0x10,ctx->r29));
    if (drawing_signs) {
        native_sign_visible=false;
        if (x>=sign_bounds[0] && x<=sign_bounds[1] && z>=sign_bounds[2] && z<=sign_bounds[3]) {
            recomp_context native=*ctx;
            func_800B93AC_C835C(rdram,&native);
            native_sign_visible=native.r2!=0;
        }
    }
    if (extra_actors) {
        func_800B93AC_C835C(rdram,ctx);
        if (ctx->r2) {ctx->r2=0;return;} // already drawn by the normal pass
    }
    // The GPU clips the actual mesh. Avoid stale 20 Hz angular rejection,
    // signed-16-bit distance wrapping and sudden edge pop during free orbit.
    ctx->r2=object_room(rdram) && object_in_range(x,z,cx,cz,radius);
}

// Save small, word-aligned game workspaces, never the display lists/vertices
// referenced by an in-flight task. The latter use our double-buffered arena.
struct SavedMemory {
    uint8_t* destination;
    std::vector<uint8_t> data;
    SavedMemory(uint8_t* rdram, uint32_t address, size_t size)
        : destination(rdram + (address & 0x7FFFFF)), data(destination,destination+size) {}
    ~SavedMemory() { std::memcpy(destination,data.data(),data.size()); }
};

void world_draw(uint8_t* rdram, recomp_context* ctx) {
    static bh::timing::Samples timings;
    bh::timing::Scope timer(timings,"world");
    drawing_world = true;
    // Legacy terrain extensions stay capped in cutscenes. The host scene is
    // bounded and reusable, so HD keeps the selected distance in every camera.
    static const bool no_cutscene_limit = env_flag("BH_NO_CUTSCENE_DISTANCE_LIMIT");
    const int mode = MEM_W(0,addr(0x80052ADC));
    const int camera = MEM_H(0,addr(0x80157590));
    const bool cinematic = mode == 3 || mode == 0xB || camera != 0;
    frame_distance = cinematic && !no_cutscene_limit && !bh::hd::enabled() ? 1.0 : view_distance();
    if (trace()) {
        static int last_mode = -1, last_camera = -1;
        static double last_distance = -1;
        if (last_mode != mode || last_camera != camera || last_distance != frame_distance) {
            std::fprintf(stderr,"[bh-video] world mode=%d camera=%d distance=%.2f requested=%.2f\n",
                mode,camera,frame_distance,view_distance());
            last_mode = mode; last_camera = camera; last_distance = frame_distance;
        }
    }
    func_80071228_801D8(rdram,ctx);
    drawing_world = false;
}

void perspective(uint8_t* rdram, recomp_context* ctx) {
    const gpr sp = ctx->r29;
    const int32_t original = MEM_W(0x14,sp);
    // The scripted camera builds this matrix BEFORE world_draw. Identify it by
    // address, not call order. Sky, shadow and scanner matrices stay native.
    if (outside && (drawing_world || bh::hd::enabled()) && ctx->r4 == MEM_W(0,addr(0x8005BB20)) + 0x180) {
        const float far = std::bit_cast<float>(original);
        if (bh::hd::enabled() && far > 0) {
            world_near = std::bit_cast<float>(MEM_W(0x10,sp));
            world_far = far;
            extended_far = std::max(far,1280.0f*float(view_distance()));
            MEM_W(0x14,sp) = std::bit_cast<int32_t>(float(extended_far));
        }
        else if (far == 1280.0f) MEM_W(0x14,sp) = std::bit_cast<int32_t>(far * float(frame_distance));
    }
    const int32_t near_saved = MEM_W(0x10,sp);
    const auto fov_saved = ctx->r6;
    if (indoor::projection_active()) {
        MEM_W(0x10,sp) = std::bit_cast<int32_t>(4.0f);
        ctx->r6 = std::bit_cast<int32_t>(indoor::field_of_view());
    }
    guPerspective(rdram,ctx);
    MEM_W(0x10,sp) = near_saved;
    ctx->r6 = fov_saved;
    MEM_W(0x14,sp) = original;
}

// N64 fog positions are projected depth (0..1000), not linear metres. Convert
// the old position to a distance, scale it, then project with the new far plane.
// Scaling the integers directly would put virtually all fog beyond the view.
double scaled_fog_depth(int16_t value, double scale) {
    constexpr double near = 15.0, far = 1280.0;
    const double z = std::clamp(value / 500.0 - 1.0,-1.0,1.0);
    const double distance = 2*near*far / (far+near-z*(far-near));
    const double new_far = far*scale;
    const double projected = (new_far+near-2*near*new_far/(distance*scale)) / (new_far-near);
    return std::clamp((projected+1)*500,0.0,1000.0);
}
int16_t scaled_fog(int16_t value, double scale) {
    return int16_t(std::lround(scaled_fog_depth(value,scale)));
}

double hd_fog_depth(int16_t value) {
    const double near=world_near, far=world_far;
    if (!(near>0 && far>near && extended_far>near)) return scaled_fog_depth(value,frame_distance);
    const double z=std::clamp(value/500.0-1.0,-1.0,1.0);
    const double distance=2*near*far/(far+near-z*(far-near))*frame_distance;
    return ((extended_far+near-2*near*extended_far/distance)/(extended_far-near)+1)*500;
}
void world_fog(uint8_t* rdram, recomp_context* ctx) {
    const int16_t start = MEM_H(0,addr(0x800313F8)), end = MEM_H(0,addr(0x800313FC));
    if (drawing_world && frame_distance > 1 && end > start) {
        const int16_t new_end = scaled_fog(end,frame_distance);
        MEM_H(0,addr(0x800313F8)) = std::min<int16_t>(scaled_fog(start,frame_distance),new_end-4);
        MEM_H(0,addr(0x800313FC)) = new_end;
    }
    func_80070FB8_7FF68(rdram,ctx);
    if (bh::hd::enabled() && drawing_world && frame_distance > 1 && end > start) {
        // F3DEX fog has signed 16-bit coefficients. At extended distances the
        // multiplier overflows; pass full precision coefficients to RT64.
        const double a=hd_fog_depth(start), b=hd_fog_depth(end);
        const float mul=float(128000.0/(b-a)), offset=float((500.0-a)*256.0/(b-a));
        uint32_t dl=MEM_W(0,addr(0x8005BB2C));
        MEM_W(0,addr(dl))=0x4846;MEM_W(4,addr(dl))=std::bit_cast<int32_t>(mul);
        MEM_W(8,addr(dl))=0x4847;MEM_W(12,addr(dl))=std::bit_cast<int32_t>(offset);
        MEM_W(0,addr(0x8005BB2C))=dl+16;
    }
    MEM_H(0,addr(0x800313F8)) = start;
    MEM_H(0,addr(0x800313FC)) = end;
}

// The original point test is also used during particle creation. Scale its
// inputs ONLY while drawing our extra terrain, so all gameplay callers retain
// their exact distances and view-cone behaviour.
void terrain_point_cull(uint8_t* rdram, recomp_context* ctx) {
    if (drawing_objects) {
        ctx->r2=object_room(rdram) && object_in_range(int16_t(ctx->r4),int16_t(ctx->r5),int16_t(ctx->r6),int16_t(ctx->r7),0);
        return;
    }
    // Water's fixed 8x8 grid is tiny. Submit all its cells so the seam with
    // distant water cannot inherit a point-based 4:3/angular rejection.
    if (drawing_water && bh::hd::enabled() && !env_flag("BH_NO_HD_WIDE_CULL")) {
        ctx->r2=1; return;
    }
    if (extra_terrain) {
        const int x = int16_t(ctx->r6), z = int16_t(ctx->r7);
        ctx->r4 = int16_t(x + (int16_t(ctx->r4)-x)/frame_distance);
        ctx->r5 = int16_t(z + (int16_t(ctx->r5)-z)/frame_distance);
    }
    func_800B9228_C81D8(rdram,ctx);
}
void terrain_effects(uint8_t* rdram, recomp_context* ctx) {
    if (!extra_terrain) func_800B9AC8_C8A78(rdram,ctx);
}

// Two arenas follow the cartridge's two graphics slots. Each has independent
// command, vertex and matrix storage, all below the port's existing HUD scratch.
struct VisualArena {
    uint32_t base = 0, dl = 0, vertices = 0, matrices = 0;
    void begin(uint8_t* rdram) {
        base = 0x80400000 + (MEM_W(0,addr(0x80031B84)) & 1)*0x180000;
        dl = base; vertices = base+0x80000; matrices = base+0x140000;
    }
    bool room() const {
        // Worst-case native 17x17 patch fits comfortably in these reserves.
        return dl < base+0x60000 && vertices < base+0x110000 && matrices < base+0x170000;
    }
} arena;

bool object_room(uint8_t* rdram) {
    // During a native traversal the live cursors advance before ExtraList has
    // committed them back to arena. Reserve room for the largest single model.
    const bool room=uint32_t(MEM_W(0,addr(0x8005BB2C)))<arena.base+0x60000 &&
        uint32_t(MEM_W(0,addr(0x8005BB34)))<arena.base+0x110000 &&
        uint32_t(MEM_W(0,addr(0x8005BB38)))<arena.base+0x170000;
    static bool reported=false;
    if (!room && !reported) {
        std::fprintf(stderr,"[bh-video] object graphics arena full; remaining models omitted this frame\n");
        reported=true;
    }
    return room;
}

void command(uint8_t* rdram, uint32_t& cursor, uint32_t w0, uint32_t w1) {
    MEM_W(0,addr(cursor)) = w0; MEM_W(4,addr(cursor)) = w1; cursor += 8;
}
// Capture the divisor selected by the cartridge scheduler, at its sole call
// to graphics setup (8000FB88). VI-arrival heuristics otherwise return zero
// after a single irregular arrival and drop interpolation for many frames.
// This is presentation metadata only: the scheduler and simulation still run
// unchanged. Attach it to this list so buffering cannot apply a later mode's
// rate to an earlier frame, and menu/cutscene changes take effect immediately.
void frame_setup(uint8_t* rdram,recomp_context* ctx) {
    const auto divisor=ctx->r3;
    func_8000F368_FF68(rdram,ctx);
    if(env_flag("BH_NO_NATIVE_FRAME_PACING")) return;
    const uint16_t rate=divisor>=1 && divisor<=3 ? 60/divisor : UINT16_MAX;
    GfxCommand cmds[2]{};
    gEXEnable(&cmds[0]);gEXSetRefreshRate(&cmds[1],rate);
    uint32_t dl=MEM_W(0,addr(0x8005BB2C));
    for(const auto& c:cmds) command(rdram,dl,c.values.word0,c.values.word1);
    MEM_W(0,addr(0x8005BB2C))=dl;
}

// Far scenery is immutable world geometry. Camera interpolation still applies,
// but matching every tree against every other tree serves no purpose.
void static_scenery_group(uint8_t* rdram, bool begin) {
    if(env_flag("BH_NO_HD_STATIC_MATCH")) return;
    GfxCommand cmds[2]{};
    uint32_t dl=MEM_W(0,addr(0x8005BB2C));
    if(begin) {
        gEXMatrixGroupNoInterpolate(cmds,G_EX_PUSH,0,G_EX_EDIT_NONE);
        for(const auto& c:cmds) command(rdram,dl,c.values.word0,c.values.word1);
    } else {
        gEXPopMatrixGroup(cmds,0);
        command(rdram,dl,cmds[0].values.word0,cmds[0].values.word1);
    }
    command(rdram,dl,0x01020040,0x00031160);
    MEM_W(0,addr(0x8005BB2C))=dl;
}
void building_group(uint8_t* rdram,uint32_t& dl,int index) {
    if(env_flag("BH_NO_HD_STATIC_MATCH")) return;
    GfxCommand cmds[2]{};
    if(index>=0) {
        // Stable identity avoids all-to-all comparisons between identical
        // houses. Bridge root/tip transforms still interpolate by order.
        gEXMatrixGroup(cmds,0x48420000U+uint32_t(index),G_EX_INTERPOLATE_DECOMPOSE,G_EX_PUSH,0,
            G_EX_COMPONENT_INTERPOLATE,G_EX_COMPONENT_INTERPOLATE,G_EX_COMPONENT_AUTO,
            G_EX_COMPONENT_AUTO,G_EX_COMPONENT_AUTO,G_EX_COMPONENT_SKIP,G_EX_COMPONENT_SKIP,
            G_EX_ORDER_LINEAR,G_EX_EDIT_NONE,G_EX_ASPECT_AUTO,G_EX_COMPONENT_SKIP,G_EX_COMPONENT_SKIP);
        for(const auto& c:cmds) command(rdram,dl,c.values.word0,c.values.word1);
    } else {
        gEXPopMatrixGroup(cmds,0);
        command(rdram,dl,cmds[0].values.word0,cmds[0].values.word1);
    }
}
// Observe actual native submissions instead of guessing from its activity
// rectangle. Native culling is camera-dependent; the activity rectangle is not
// evidence that a shell was drawn. Keep all door/trigger work in that pass.
std::array<bool,255> native_buildings{};
bool collecting_buildings=false, native_building_group=false;
bool building_handoff() {
    return bh::hd::enabled() && !env_flag("BH_NO_HD_BUILDING_HANDOFF");
}
void building_matrix(uint8_t* rdram,recomp_context* ctx) {
    // USA building root call at 80118CDC: s1 holds the instance index.
    // Attachments use a null scale argument and must not start another group.
    if(collecting_buildings && uint32_t(ctx->r4)==0x80052B40 &&
       uint32_t(ctx->r5)==0x80052B48 && uint32_t(ctx->r6)==0x800311A0 && ctx->r17<255) {
        const unsigned index=ctx->r17;
        native_buildings[index]=true;
        uint32_t dl=MEM_W(0,addr(0x8005BB2C));
        if(native_building_group) building_group(rdram,dl,-1);
        building_group(rdram,dl,index);
        native_building_group=true;
        MEM_W(0,addr(0x8005BB2C))=dl;
    }
    func_800039D0_45D0(rdram,ctx);
}

struct ExtraList {
    uint8_t* rdram;
    uint32_t original_dl, original_vertices, original_matrices;
    explicit ExtraList(uint8_t* ram) : rdram(ram) {
        original_dl = MEM_W(0,addr(0x8005BB2C));
        original_vertices = MEM_W(0,addr(0x8005BB34));
        original_matrices = MEM_W(0,addr(0x8005BB38));
        command(rdram,original_dl,0x06000000,arena.dl & 0x1FFFFFFF);
        MEM_W(0,addr(0x8005BB2C)) = arena.dl;
        MEM_W(0,addr(0x8005BB34)) = arena.vertices;
        MEM_W(0,addr(0x8005BB38)) = arena.matrices;
    }
    ~ExtraList() {
        arena.dl = MEM_W(0,addr(0x8005BB2C));
        arena.vertices = MEM_W(0,addr(0x8005BB34));
        arena.matrices = MEM_W(0,addr(0x8005BB38));
        command(rdram,arena.dl,0xB8000000,0);
        MEM_W(0,addr(0x8005BB2C)) = original_dl;
        MEM_W(0,addr(0x8005BB34)) = original_vertices;
        MEM_W(0,addr(0x8005BB38)) = original_matrices;
    }
};

// The terrain window is also consulted by vehicles and signs. Widen it
// during these finite draw traversals only; never during world simulation.
struct ObjectPass {
    SavedMemory bounds;
    bool previous;
    ObjectPass(uint8_t* rdram) : bounds(rdram,0x801493AC,16),previous(drawing_objects) {
        drawing_objects=true;
        MEM_W(0,addr(0x801493AC))=65536;MEM_W(0,addr(0x801493B0))=-65536;
        MEM_W(0,addr(0x801493B4))=65536;MEM_W(0,addr(0x801493B8))=-65536;
    }
    ~ObjectPass() {drawing_objects=previous;}
};
bool extend_objects() {return drawing_world && object_distance()!=1 && arena.room();}
void vehicles(uint8_t* rdram,recomp_context* ctx) {
    // The player pass also substitutes the selected character's driver model.
    if (ctx->r4) {bh::daisy::vehicle_draw(rdram,ctx);return;}
    if (!extend_objects()) {func_8010065C_10F60C(rdram,ctx);return;}
    const int min_x=MEM_W(0,addr(0x801493B0))-512,max_x=MEM_W(0,addr(0x801493AC))+512;
    const int min_z=MEM_W(0,addr(0x801493B8))-512,max_z=MEM_W(0,addr(0x801493B4))+512;
    {
        ExtraList list(rdram);ObjectPass pass(rdram);
        func_8010065C_10F60C(rdram,ctx);
    }
    // Keep the game's near-vehicle list exactly local for subsequent callers.
    // Rendering additional models must not enlarge interaction/collision sets.
    const int count=std::clamp(int(MEM_H(0,addr(0x80158FE0))),0,128);
    int near=0;
    for (int i=0;i<count;++i) {
        const int id=MEM_BU(i,addr(0x80158F00));
        if(id>=128) continue;
        const gpr v=addr(0x8004DCD0+id*0x5C);
        const int x=MEM_H(0,v),z=MEM_H(4,v);
        if(x>=min_x && x<=max_x && z>=min_z && z<=max_z) MEM_B(near++,addr(0x80158F00))=id;
    }
    MEM_H(0,addr(0x80158FE0))=near;
}
template<recomp_func_t* Original> void object_pass(uint8_t* rdram,recomp_context* ctx) {
    if (!extend_objects()) {Original(rdram,ctx);return;}
    ExtraList list(rdram);ObjectPass pass(rdram);
    Original(rdram,ctx);
}
void sign_interaction(uint8_t* rdram,recomp_context* ctx) {
    if (drawing_signs && !native_sign_visible) {
        // Both sign registrations ignore the return value. Do not allocate a
        // dummy slot: even a temporary allocation can evict a real doorway.
        ctx->r2=-1;
        return;
    }
    func_8012D700_13C6B0(rdram,ctx);
}
void signs(uint8_t* rdram,recomp_context* ctx) {
    if (!extend_objects()) {func_801365E0_145590(rdram,ctx);return;}
    sign_bounds={MEM_W(0,addr(0x801493B0)),MEM_W(0,addr(0x801493AC)),
                 MEM_W(0,addr(0x801493B8)),MEM_W(0,addr(0x801493B4))};
    drawing_signs=true;
    native_sign_visible=false;
    object_pass<func_801365E0_145590>(rdram,ctx);
    drawing_signs=false;
}
void gates(uint8_t* rdram,recomp_context* ctx) {
    drawing_gates=extend_objects();
    object_pass<func_800BD360_CC310>(rdram,ctx);
    drawing_gates=false;
}

void terrain(uint8_t* rdram, recomp_context* ctx) {
    const gpr native_vertices=MEM_W(0,addr(0x8005BB34));
    const bool static_ground=drawing_world && frame_distance>1 && bh::hd::enabled();
    if(static_ground) static_scenery_group(rdram,true);
    func_800B9DB8_C8D68(rdram,ctx);
    if(static_ground) static_scenery_group(rdram,false);
    arena.begin(rdram);
    if (drawing_world && frame_distance > 1 && bh::hd::enabled()) { bh::hd::emit(rdram,uint32_t(native_vertices)); return; }
    if (!drawing_world || frame_distance <= 1) return;
    SavedMemory ring(rdram,0x80151DD8,0xDA8); // ring, colours, transient shading
    SavedMemory work(rdram,0x8014F838,0x4F4); // terrain/road working lists and counters
    SavedMemory texture_age(rdram,0x8021EA30,0x1000);
    SavedMemory center(rdram,0x80149434,4);
    const int map_x = MEM_BU(0x964,addr(0x80151DD8));
    const int map_z = MEM_BU(0x965,addr(0x80151DD8));
    const int cx = MEM_H(0,addr(0x80149434)), cz = MEM_H(2,addr(0x80149434));
    const gpr map = MEM_W(0,addr(0x8014F8A0));
    const uint32_t mode = MEM_W(0,addr(0x8014F838));
    unsigned patches = 0;
    extra_terrain = true;
    // The 18x18 vertices cover 16 full cells: the two boundary cells slide
    // with the camera. Adjacent patches meet at that sliding edge.
    for (int dz = -1; dz <= 1; ++dz) for (int dx = -1; dx <= 1; ++dx) {
        if ((!dx && !dz) || !arena.room()) continue;
        const int mx = map_x + dx*16, mz = map_z + dz*16;
        // Do not wrap a distant patch across the finite map or sample beyond it.
        if (mx < 1 || mz < 1 || mx+19 >= 255 || mz+19 >= 255) continue;
        const int px = cx+dx*4096, pz = cz+dz*4096;
        if (px < -30208 || px > 30208 || pz < -30208 || pz > 30208) continue;
        recomp_context call = *ctx;
        call.r29 = addr(kStack);
        call.r4 = (mx-128)*256; call.r5 = (mz-128)*256;
        call.r6 = call.r7 = 4096;
        func_800B960C_C85BC(rdram,&call);
        if (!call.r2) continue;
        MEM_H(0,addr(0x80149434)) = px; MEM_H(2,addr(0x80149434)) = pz;
        MEM_W(0,addr(0x8014F838)) = 0; // no second weather/fog update
        std::memset(rdram+0x152740,0,0x43C); // distant patches have no local light stamps
        call.r4 = mx; call.r5 = mz; call.r6 = map; call.r7 = 0;
        func_800B4050_C3000(rdram,&call);
        {
            ExtraList list(rdram);
            call.r4 = 0;
            func_800B9DB8_C8D68(rdram,&call);
        }
        ++patches;
    }
    MEM_W(0,addr(0x8014F838)) = mode;
    extra_terrain = false;
    static unsigned reports = 0;
    if (trace() && ++reports % 40 == 0)
        std::fprintf(stderr,"[bh-video] distance=%.2f extra terrain patches=%u dl=%u vertices=%u native span=%d,%d to %d,%d\n",
            frame_distance,patches,arena.dl-arena.base,arena.vertices-arena.base-0x80000,
            MEM_H(0,native_vertices),MEM_H(4,native_vertices),
            MEM_H(17*16,native_vertices),MEM_H(17*18*16+4,native_vertices));
}

// The native building pass combines door rendering and interaction registration.
// The far pass reads the level's resolved attachment definitions and submits only
// display lists, under the shell's existing root matrix. All doors use a fixed
// pose until their building is submitted by the native pass.
void door_transform(uint8_t* rdram, recomp_context& call, uint32_t& dl,
                    int x, int y, int z, int yaw, bool mirror = false) {
    constexpr uint32_t translation = kScratch + 48, rotation = kScratch + 56;
    constexpr uint32_t scale = kScratch + 64;
    MEM_H(0, addr(translation)) = x;
    MEM_H(2, addr(translation)) = y;
    MEM_H(4, addr(translation)) = z;
    MEM_H(0, addr(rotation)) = yaw;
    MEM_H(2, addr(rotation)) = 0;
    MEM_H(4, addr(rotation)) = 0;
    if (mirror) {
        MEM_H(0, addr(scale)) = -256;
        MEM_H(2, addr(scale)) = 256;
        MEM_H(4, addr(scale)) = 256;
    }
    const uint32_t matrix = MEM_W(0, addr(0x8005BB38));
    call.r4 = addr(translation);
    call.r5 = addr(rotation);
    call.r6 = mirror ? addr(scale) : 0;
    call.r7 = addr(matrix);
    func_800039D0_45D0(rdram, &call);
    command(rdram, dl, 0x01040040, matrix & 0x1FFFFFFF); // push/multiply
    MEM_W(0, addr(0x8005BB38)) = matrix + 64;
}

void door_mesh(uint8_t* rdram, uint32_t& dl, uint32_t mesh, bool mirror = false) {
    if (mirror) {
        command(rdram, dl, 0xB6000000, 0x2000); // clear back culling
        command(rdram, dl, 0xB7000000, 0x1000); // cull front
    }
    command(rdram, dl, 0x06000000, mesh);
    if (mirror) {
        command(rdram, dl, 0xB6000000, 0x1000);
        command(rdram, dl, 0xB7000000, 0x2000);
    }
    command(rdram, dl, 0xBD000000, 0); // pop back to parent
}

void static_door(uint8_t* rdram, recomp_context& call, uint32_t& dl, gpr reference,
                 gpr prop, int kind, int room, bool damaged) {
    const uint32_t leaf = MEM_W(0, prop);
    if (!leaf) return; // native collision-only entrance
    const int layout = damaged ? 1 : MEM_H(0x16, prop);
    const int width = MEM_HU(0xC, prop);
    const int rotation = (MEM_H(6, reference) & 3) * 0x4000;
    command(rdram, dl, 0xB6000000, 0x20000); // native unlit door materials
    door_transform(rdram, call, dl, MEM_H(0, reference), MEM_H(2, reference),
                   MEM_H(4, reference), rotation + (kind == 4 ? 0x8000 : 0));
    const uint32_t frame = MEM_W(8, prop);
    if (frame) {
        command(rdram, dl, 0xFCFFFFFF, 0xFFFE7838);
        command(rdram, dl, 0x06000000, frame);
    }
    const int hinge = (layout & 8) ? -width : (layout & 1) ? width / 2 :
                      (layout & 0x40) ? (-width >> 1) : 0;
    const bool reverse = MEM_H(0x12, prop) == 5;
    const int yaw = ((layout & 0x10) != 0) != reverse ? 0x8000 : 0;
    if (room == 0xF0) command(rdram, dl, 0x06000000, 0x0504E888);
    const uint32_t color = uint32_t(MEM_W(0x10, reference)) & 0xFFFFFF00;
    command(rdram, dl, 0xFA000000, color);
    door_transform(rdram, call, dl, hinge, (layout & 4) ? 122 : 0, -2, yaw);
    door_mesh(rdram, dl, damaged ? 0x05038A00 : leaf);
    if (layout & 2) {
        door_transform(rdram, call, dl, -hinge, 0, -2,
                       (reverse || (layout & 0x10)) ? 0x8000 : 0, true);
        door_mesh(rdram, dl, leaf, true);
    }
    if (layout & 4) {
        door_transform(rdram, call, dl, 0, 41, -12, 0);
        door_mesh(rdram, dl, 0x0504EC90);
    }
    command(rdram, dl, 0xFA000000, 0);
    command(rdram, dl, 0xBD000000, 0); // attachment mount
    command(rdram, dl, 0xB7000000, 0x20000);
}

bool mission_door(uint8_t* rdram, int building_index) {
    // Native first-door exception for a scripted building with no room ID.
    for (int i = 0; i < 15; ++i)
        if (MEM_H(i * 8, addr(0x80148620)) == building_index) return true;
    return false;
}

void distant_doors(uint8_t* rdram, recomp_context& call, uint32_t& dl,
                   gpr instance, int building_index, gpr definition) {
    const int type = MEM_BU(6, instance);
    const bool damaged = (MEM_W(8, instance) & 0x4000) != 0;
    int ordinal = 0;
    for (int i = 31; i >= 0 && ordinal < 3; --i) {
        const gpr reference = addr(0x800522C0 + i * 0x14);
        if (MEM_W(0xC, reference) != type || !MEM_BU(0x13, reference)) continue;
        const int room = MEM_BU(0x12 + ordinal, instance);
        const bool first = ordinal++ == 0;
        if (room == 0xFF && !(first && mission_door(rdram, building_index))) continue;
        const int kind = MEM_BU(8, reference);
        if (kind >= 27) continue;
        static_door(rdram, call, dl, reference, addr(0x80148390 + kind * 0x18), kind, room, damaged);
    }
    if (damaged) return;
    const int action = MEM_BU(0x1B, definition);
    // Greece's sliding gates are a separate scripted pair. Sample their existing
    // separation; the native action owns the proximity test, motion and sound.
    if (action == 4) {
        const uint32_t panel = MEM_W(4 * 20 + 16, addr(0x801486A0));
        if (panel) {
            const int x = 146 + MEM_BU(0xD, instance);
            door_transform(rdram, call, dl, x, 94, 0, 0);
            door_mesh(rdram, dl, panel);
            door_transform(rdram, call, dl, -x, 94, 0, 0, true);
            door_mesh(rdram, dl, panel, true);
        }
    }
    // Java's four destructible hangar panels are drawn by a separate building
    // action (80121128). Read the existing position and destruction bits without
    // running the action, which also advances the panels and registers hits.
    if (action != 8 || (MEM_W(8, instance) & 1)) return;
    const bool reversed = MEM_H(4, instance) >= 0x5300;
    const int offset = reversed ? MEM_BU(0x15, instance) : 0;
    for (int panel = 0; panel < 4; ++panel) {
        if (MEM_BU(0xD, instance) & (1 << panel)) continue;
        const bool mirror = (panel & 1) == 0;
        int x = (mirror ? 1 : -1) * (96 + offset);
        int z = panel < 2 ? 417 : -417;
        door_transform(rdram, call, dl, reversed ? -x : x, 0, reversed ? -z : z,
                       reversed ? 0x8000 : 0, mirror);
        door_mesh(rdram, dl, 0x0A01D390, mirror);
    }
}

// Far buildings are visual shells. Calling the ordinary building pass with a
// larger activity window would also register doors, triggers and special level
// actions. Read the already-loaded instance/model tables instead, and submit
// only shell and static door geometry with the original matrix builder.
void buildings(uint8_t* rdram, recomp_context* ctx) {
    native_buildings.fill(false);
    collecting_buildings=drawing_world && building_handoff();
    native_building_group=false;
    func_80118774_127724(rdram,ctx);
    collecting_buildings=false;
    if(native_building_group) {
        uint32_t dl=MEM_W(0,addr(0x8005BB2C));
        building_group(rdram,dl,-1);
        command(rdram,dl,0x01020040,0x00031160);
        MEM_W(0,addr(0x8005BB2C))=dl;
        native_building_group=false;
    }
    const double scale=bh::hd::enabled() ? object_distance() : frame_distance;
    if (!drawing_world || scale==1 || !arena.room()) return;
    const int cx = MEM_H(0,addr(0x80149434)), cz = MEM_H(2,addr(0x80149434));
    const int extension = scale==0 ? 131072 : int(2048*(scale-1));
    unsigned count = 0, bridges = 0;
    ExtraList list(rdram);
    uint32_t dl = MEM_W(0,addr(0x8005BB2C));
    command(rdram,dl,0xBA000E02,0x8000); // texture LUT RGBA16
    command(rdram,dl,0xB7000000,0x22000); // lighting, back-face culling
    MEM_W(0,addr(0x8005BB2C)) = dl;
    for (int i = 0; i < 255 && object_room(rdram); ++i) {
        const gpr instance = addr(0x80050AD8 + i*0x18);
        const unsigned type = MEM_BU(6,instance);
        const uint32_t flags = MEM_W(8,instance);
        if (type >= 31 || !(flags & 0x1000)) continue;
        const bool bridge=type==MEM_BU(0,addr(0x8015EA28));
        const int level=MEM_W(0,addr(0x80047F90));
        if(bridge && (level<1 || level>4)) continue;
        const gpr definition = addr(0x80259090 + type*0x20);
        const int x = MEM_H(0,instance), z = MEM_H(4,instance);
        const bool big = MEM_H(0x10,definition) >= 801 || MEM_H(0x12,definition) >= 801;
        const int slack = big ? 1200 : 0;
        const int min_x = cx-2304-slack, min_z = cz-2304-slack;
        const int max_x = cx+2048+slack, max_z = cz+3248;
        // Fill only the shells actually missing from the native submission.
        // This also covers its angular rejection and the oversized exclusion
        // band at the near/far boundary without expanding gameplay activity.
        if(building_handoff()) {
            if(native_buildings[i]) continue;
        } else if (x >= min_x && x < max_x && z >= min_z && z < max_z) continue;
        if (x < min_x-extension || x >= max_x+extension || z < min_z-extension || z >= max_z+extension) continue;
        if(bridge && !building_handoff()) {
            // A bridge end inside the native window also draws its partner.
            // Exclude both to avoid overlapping spans as the camera crosses it.
            recomp_context pair=*ctx;pair.r29=addr(kStack);
            pair.r4=x;pair.r5=z;pair.r6=addr(kScratch+32);pair.r7=addr(kScratch+36);
            func_80115F20_124ED0(rdram,&pair);
            bool native_pair=false;
            for(uint32_t out:{kScratch+32,kScratch+36}) {
                const int index=MEM_H(0,addr(out));
                if(index<0 || index>=255) continue;
                const gpr other=addr(0x80050AD8+index*0x18);
                const int ox=MEM_H(0,other),oz=MEM_H(4,other);
                if(ox>=min_x && ox<max_x && oz>=min_z && oz<max_z) native_pair=true;
            }
            if(native_pair) continue;
        }
        uint32_t model = MEM_W((flags & 0x4000) ? 4 : 0,definition);
        if (!model) model = MEM_W(0,definition);
        if (!model) continue;
        recomp_context call = *ctx;
        call.r29 = addr(kStack);
        for (int axis=0;axis<3;++axis) {
            MEM_H(axis*2,addr(kScratch)) = MEM_H(axis*2,instance) >> 2;
            MEM_H(axis*2,addr(kScratch+8)) = axis ? 0 : (flags & 3)*0x4000;
        }
        call.r4 = addr(kScratch); call.r5 = addr(kScratch+8);
        call.r6 = addr(0x800311A0); call.r7 = MEM_W(0,addr(0x8005BB38));
        const uint32_t matrix = call.r7;
        func_800039D0_45D0(rdram,&call);
        dl = MEM_W(0,addr(0x8005BB2C));
        building_group(rdram,dl,i);
        command(rdram,dl,0x01020040,matrix & 0x1FFFFFFF);
        MEM_W(0,addr(0x8005BB38)) = matrix+0x40;
        if(bridge) {
            call.r4=x>>8;call.r5=z>>8;
            func_80118670_127620(rdram,&call);
            const int angle=int16_t(call.r2);
            const float span=MEM_BU(0xD,instance)*128-128;
            const double radians=angle*(kTau/65536.0);
            // Native bridge lists keep root vertices in the RSP cache and
            // join them to tip vertices transformed by this second matrix.
            // The span length also controls the native texture repetition.
            MEM_H(0,addr(kScratch))=int16_t(span*(angle==0x400 ? 1 : std::cos(radians)));
            MEM_H(2,addr(kScratch))=int16_t(span*std::sin(radians));
            MEM_H(4,addr(kScratch))=0;
            call.r4=addr(kScratch);call.r5=call.r6=0;call.r7=matrix+0x40;
            func_800039D0_45D0(rdram,&call);
            command(rdram,dl,0xB6000000,0x20000); // lighting off, native bridge material
            command(rdram,dl,0x06000000,MEM_W(level*4,addr(0x80140A00)));
            command(rdram,dl,0x01040040,(matrix+0x40)&0x1FFFFFFF); // push/multiply tip
            command(rdram,dl,0xBB002801,(uint32_t(MEM_BU(0xD,instance))<<28)|0x2000);
            command(rdram,dl,0x06000000,MEM_W(level*4,addr(0x80140A14)));
            if(angle!=0x400) command(rdram,dl,0x06000000,MEM_W(level*4,addr(0x80140A28)));
            command(rdram,dl,0xBD000000,0);
            command(rdram,dl,0xBA000E02,0x8000);
            command(rdram,dl,0xB7000000,0x20000);
            MEM_W(0,addr(0x8005BB38))=matrix+0x80;
            ++bridges;
        } else command(rdram,dl,0x06000000,model);
        if (bh::hd::enabled()) distant_doors(rdram,call,dl,instance,i,definition);
        building_group(rdram,dl,-1);
        MEM_W(0,addr(0x8005BB2C)) = dl;
        ++count;
    }
    dl = MEM_W(0,addr(0x8005BB2C));
    command(rdram,dl,0x01020040,0x00031160); // original world modelview
    command(rdram,dl,0xE8000000,0); // tile sync
    command(rdram,dl,0xBA000E02,0); // texture LUT none
    MEM_W(0,addr(0x8005BB2C)) = dl;
    static unsigned reports = 0;
    if (trace() && ++reports % 40 == 0) std::fprintf(stderr,"[bh-video] distant building shells=%u bridge_ends=%u\n",count,bridges);
}

void water_alpha(uint8_t* rdram, recomp_context* ctx) {
    if (drawing_shields) { ctx->r2=uint8_t(ctx->r7); return; }
    if (drawing_water && frame_distance>1 && bh::hd::enabled() && !env_flag("BH_NO_HD_WATER")) {
        ctx->r2=uint8_t(ctx->r7); return;
    }
    if (drawing_water) {
        ctx->r4 = int16_t(int16_t(ctx->r4)/frame_distance);
        ctx->r5 = int16_t(int16_t(ctx->r5)/frame_distance);
    }
    func_800BA52C_C94DC(rdram,ctx);
}

// Keep the cartridge's live shield links, gate state, texture animation and
// height. Only its draw-local rectangle clip and opacity falloff are bypassed.
void shield_clip(uint8_t* rdram,recomp_context* ctx) {
    if(drawing_shields || drawing_gates) {ctx->r2=1;return;}
    func_800BB3D0_CA380(rdram,ctx);
}
void shields(uint8_t* rdram,recomp_context* ctx) {
    const bool extend=bh::hd::enabled() && drawing_world && frame_distance>1 &&
        !env_flag("BH_NO_HD_SHIELDS") && arena.room();
    if(extend) {
        ExtraList list(rdram);drawing_shields=true;
        func_800BB5E0_CA590(rdram,ctx);
        drawing_shields=false;
    } else func_800BB5E0_CA590(rdram,ctx);
}

int water_grid_center(int position) {
    // The native grid rounds to 512, with half-way cases away from zero.
    return (position + (position > 0 ? 256 : position < 0 ? -256 : 0)) / 512 * 512;
}

void water(uint8_t* rdram, recomp_context* ctx) {
    const gpr index = ctx->r4, mode = ctx->r5;
    const uint32_t native_vertices=MEM_W(0,addr(0x8005BB34));
    drawing_water = drawing_world;
    func_800BA5B0_C9560(rdram,ctx);
    if (!bh::hd::enabled() && drawing_world && frame_distance > 1 && arena.room() && index == 0 &&
        MEM_W(0,addr(0x80052ADC)) == 1) {
        // Water has its own 8x8 grid (512-unit cells), centered in the view
        // record rather than the terrain ring. Its native function is draw-only.
        SavedMemory view(rdram,0x80052B24,4);
        SavedMemory cull_work(rdram,0x8014F854,4);
        const int cx = water_grid_center(MEM_H(0,addr(0x80052B24)));
        const int cz = water_grid_center(MEM_H(2,addr(0x80052B24)));
        extra_terrain = true;
        for (int dz=-1;dz<=1;++dz) for (int dx=-1;dx<=1;++dx) {
            if ((!dx&&!dz) || !arena.room()) continue;
            const int x=cx+dx*4096,z=cz+dz*4096;
            if (std::abs(x)>29000 || std::abs(z)>29000) continue;
            recomp_context call=*ctx; call.r29=addr(kStack);
            call.r4=x-2304;call.r5=z-2304;call.r6=call.r7=4096;
            func_800B960C_C85BC(rdram,&call);
            if (!call.r2) continue;
            MEM_H(0,addr(0x80052B24))=x;MEM_H(2,addr(0x80052B24))=z;
            ExtraList list(rdram);
            call.r4=index;call.r5=mode;
            func_800BA5B0_C9560(rdram,&call);
        }
        extra_terrain = false;
    }
    if (bh::hd::enabled() && drawing_world && frame_distance>1 && index==0) bh::hd::emit_water(rdram,native_vertices);
    drawing_water = false;
}

// Static scenery is instantiated in a saved render-only workspace. Cache the
// native matrices/quad vertices, including per-level dimensions and variants.
// Hash terrain and scenery cells so broken trees never reappear in the distance.
struct SceneryCell {
    uint64_t fingerprint=0;
    std::vector<std::array<uint8_t,80>> objects;
};
std::array<SceneryCell,4096> scenery;
void hd_trees(uint8_t* rdram,recomp_context* ctx) {
    if(!drawing_world || frame_distance<=1 || env_flag("BH_NO_HD_PROPS") || !arena.room()) return;
    const auto begin=std::chrono::steady_clock::now();
    constexpr uint32_t pool=0x80259D90,pool_size=150*80;
    SavedMemory saved_pool(rdram,pool,pool_size),saved_bookkeeping(rdram,0x8014D200,0xF8);
    const int cx=(MEM_H(0,addr(0x80149434))-0x880)>>8;
    const int cz=(MEM_H(2,addr(0x80149434))-0x880)>>8;
    auto clear=[&] {
        for(int i=0;i<150;++i) { MEM_B(2,addr(pool+i*80))=-1; MEM_B(i,addr(0x8014D200))=i; }
        MEM_W(0,addr(0x8014D2E8))=MEM_W(0,addr(0x8014D2EC))=0;
        MEM_W(0,addr(0x8014D2F0))=cx>>2;MEM_W(0,addr(0x8014D2F4))=cz>>2;
    };
    const uint32_t map=MEM_W(0,addr(0x8014F8A0));
    if(map<0x80000400 || map>0x803E0000) return;
    unsigned rebuilt=0,total=0,submitted=0;
    for(int z=0;z<64;++z) for(int x=0;x<64;++x) {
        const unsigned pattern=MEM_BU(z*64+x,addr(0x80221A30));
        uint64_t hash=1469598103934665603ULL;
        auto mix=[&](unsigned v){hash=(hash^v)*1099511628211ULL;};
        mix(MEM_W(0,addr(0x80047F90)));
        mix(pattern);
        if(pattern!=255) {
            for(int i=0;i<16;++i) mix(MEM_HU(pattern*32+i*2,addr(0x8021FA30)));
            for(int dz=0;dz<=4;++dz) for(int dx=0;dx<=4;++dx)
                mix(MEM_HU((((z*4+dz)&255)*256+((x*4+dx)&255))*2,addr(map))&63);
        }
        auto& cell=scenery[z*64+x];
        if(cell.fingerprint!=hash) {
            cell.objects.clear();clear();
            if(pattern!=255) {
                recomp_context call=*ctx;call.r29=addr(kStack);call.r4=12;call.r5=x-32;call.r6=z-32;
                func_80076A10_859C0(rdram,&call);
                for(int i=0;i<150;++i) if(MEM_B(2,addr(pool+i*80))!=-1) {
                    std::array<uint8_t,80> object;
                    std::memcpy(object.data(),rdram+((pool+i*80)&0x7FFFFF),80);
                    cell.objects.push_back(object);
                }
            }
            cell.fingerprint=hash;++rebuilt;
        }
        total+=cell.objects.size();
    }
    clear();int count=0;
    auto flush=[&] {
        if(!count) return;
        ExtraList list(rdram);
        recomp_context call=*ctx;call.r29=addr(kStack);
        static_scenery_group(rdram,true);
        const uint32_t start=MEM_W(0,addr(0x8005BB2C));
        func_8007764C_865FC(rdram,&call);
        const uint32_t end=MEM_W(0,addr(0x8005BB2C));
        const uint32_t copy=MEM_W(0,addr(0x8005BB34));
        const uint32_t bytes=count*80;
        std::memcpy(rdram+(copy&0x7FFFFF),rdram+(pool&0x7FFFFF),bytes);
        MEM_W(0,addr(0x8005BB34))=copy+bytes;
        for(uint32_t p=start;p<end;p+=8) {
            const uint8_t op=uint32_t(MEM_W(0,addr(p)))>>24;
            const uint32_t target=uint32_t(MEM_W(4,addr(p)))&0x1FFFFFFF;
            if((op==1||op==4)&&target>=(pool&0x1FFFFFFF)&&target<(pool&0x1FFFFFFF)+bytes)
                MEM_W(4,addr(p))=(copy&0x1FFFFFFF)+target-(pool&0x1FFFFFFF);
        }
        static_scenery_group(rdram,false);
        submitted+=count;count=0;clear();
    };
    for(int z=0;z<64;++z) for(int x=0;x<64;++x) {
        if(!arena.room()) break;
        for(const auto& object:scenery[z*64+x].objects) {
            const int tile=object[1^3];
            const int tx=(x-32)*4+(tile&3),tz=(z-32)*4+(tile>>2);
            if(tx>=cx && tx<cx+16 && tz>=cz && tz<cz+16) continue;
            std::memcpy(rdram+((pool+count*80)&0x7FFFFF),object.data(),80);
            if(++count==150) {flush();if(!arena.room()) break;}
        }
    }
    flush();
    static unsigned reports=0;
    if(trace() && (rebuilt || ++reports%100==0)) std::fprintf(stderr,
        "[bh-hd] scenery total=%u submitted=%u rebuilt=%u ms=%.3f arena_full=%d\n",total,submitted,rebuilt,
        std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-begin).count(),!arena.room());
}

void trees(uint8_t* rdram, recomp_context* ctx) {
    func_8007764C_865FC(rdram,ctx);
    if (bh::hd::enabled()) { hd_trees(rdram,ctx); return; }
    if (!drawing_world || frame_distance <= 1 || !arena.room()) return;
    // Generate visual objects from the current (possibly damaged) scenery map
    // in a saved workspace. The normal active/falling-tree pool stays intact.
    constexpr uint32_t pool=0x80259D90, pool_size=150*0x50;
    SavedMemory objects(rdram,pool,pool_size);
    SavedMemory bookkeeping(rdram,0x8014D200,0xF8);
    SavedMemory cull_work(rdram,0x8014F854,4);
    const int cell_x=(MEM_H(0,addr(0x80149434))-0x880)>>10;
    const int cell_z=(MEM_H(2,addr(0x80149434))-0x880)>>10;
    const int extra=int(std::ceil((frame_distance-1)*2));
    auto clear_pool = [&] {
        for (int i=0;i<150;++i) {
            MEM_B(2,addr(pool+i*0x50))=-1;
            MEM_B(i,addr(0x8014D200))=i;
        }
        MEM_W(0,addr(0x8014D2E8))=0;
        MEM_W(0,addr(0x8014D2EC))=0;
        MEM_W(0,addr(0x8014D2F0))=cell_x;
        MEM_W(0,addr(0x8014D2F4))=cell_z;
    };
    unsigned count=0;
    auto flush = [&] {
        const int n=MEM_W(0,addr(0x8014D2E8));
        if (!n) return;
        ExtraList list(rdram);
        recomp_context call=*ctx;call.r29=addr(kStack);
        const uint32_t start=MEM_W(0,addr(0x8005BB2C));
        func_8007764C_865FC(rdram,&call);
        const uint32_t end=MEM_W(0,addr(0x8005BB2C));
        const uint32_t copy=MEM_W(0,addr(0x8005BB34));
        std::memcpy(rdram+(copy&0x7FFFFF),rdram+(pool&0x7FFFFF),pool_size);
        MEM_W(0,addr(0x8005BB34))=copy+pool_size;
        // Matrices and billboard vertices embedded in the temporary pool must
        // survive until this graphics slot is consumed. Retarget only those
        // commands, leaving all ROM model/texture references unchanged.
        for (uint32_t p=start;p<end;p+=8) {
            const uint8_t op=uint32_t(MEM_W(0,addr(p)))>>24;
            const uint32_t target=uint32_t(MEM_W(4,addr(p)))&0x1FFFFFFF;
            if ((op==1 || op==4) && target>=(pool&0x1FFFFFFF) && target<(pool&0x1FFFFFFF)+pool_size)
                MEM_W(4,addr(p))=(copy&0x1FFFFFFF)+target-(pool&0x1FFFFFFF);
        }
        count+=n;
        clear_pool();
    };
    clear_pool();
    extra_terrain=true;
    for (int z=cell_z-extra;z<cell_z+5+extra;++z) for (int x=cell_x-extra;x<cell_x+5+extra;++x) {
        if (x>=cell_x && x<cell_x+5 && z>=cell_z && z<cell_z+5) continue;
        if (!arena.room()) continue;
        recomp_context call=*ctx;call.r29=addr(kStack);
        call.r4=x*1024;call.r5=z*1024;call.r6=call.r7=1024;
        func_800B960C_C85BC(rdram,&call);
        if (!call.r2) continue;
        if (MEM_W(0,addr(0x8014D2E8))>86) flush(); // a cell contains at most 64 props
        call.r4=12;call.r5=x;call.r6=z;
        func_80076A10_859C0(rdram,&call);
    }
    flush();
    extra_terrain=false;
    static unsigned reports=0;
    if (trace() && ++reports%40==0) std::fprintf(stderr,"[bh-video] distant scenery props=%u\n",count);
}

// Animated humans have a separate CPU-selected four-level mesh table. Its
// first distance threshold selects the complete mesh, independent of branch-Z.
void complex_objects(uint8_t* rdram, recomp_context* ctx) {
    const int32_t original = MEM_W(0, addr(0x80141E18));
    if (high_detail()) write_float(rdram, 0x80141E18, 1000000.0f);
    func_8007C044_8AFF4(rdram,ctx);
    if (extend_objects()) {
        // The native pass owns on-screen flags, animation counters and RNG.
        // Add only models it rejected, then discard every actor/RNG mutation
        // from the extra draw. Never expand the 64-entry active actor list.
        SavedMemory actors(rdram,0x80048198,255*0x50);
        SavedMemory random(rdram,0x800476C0,4);
        ExtraList list(rdram);ObjectPass pass(rdram);
        extra_actors=true;
        func_8007C044_8AFF4(rdram,ctx);
        extra_actors=false;
    }
    MEM_W(0, addr(0x80141E18)) = original;
}

struct Vec3 {
    float x = 0, y = 0, z = 0;
    Vec3 operator+(Vec3 b) const { return {x+b.x, y+b.y, z+b.z}; }
    Vec3 operator-(Vec3 b) const { return {x-b.x, y-b.y, z-b.z}; }
    Vec3 operator*(float s) const { return {x*s, y*s, z*s}; }
};
float length(Vec3 v) { return std::sqrt(v.x*v.x + v.y*v.y + v.z*v.z); }
Vec3 read_vec(uint8_t* rdram, uint32_t p) {
    return {read_float(rdram,p), read_float(rdram,p+4), read_float(rdram,p+8)};
}
void write_vec(uint8_t* rdram, uint32_t p, Vec3 v) {
    write_float(rdram,p,v.x); write_float(rdram,p+4,v.y); write_float(rdram,p+8,v.z);
}
struct ShoulderState {
    uint32_t player = 0;
    Vec3 previous{}, target{};
    float distance = 300, blend = 0, stride = 0;
} shoulder;

bool camera_allowed(uint8_t* rdram) {
    const uint32_t player=MEM_W(0,addr(0x80052B34));
    return outside && player>=0x80000400 && player<0x80400000 &&
        MEM_W(0,addr(0x80052ADC))==1 && MEM_W(0,addr(0x80048188))==0 &&
        MEM_H(0,addr(0x80157590))==0 && MEM_W(0,addr(0x8016017C))==0 &&
        !(MEM_W(0,addr(0x80157A28)) & (0x2|0x4|0x10|0x20|0x200|0x2000));
}
bool shoulder_allowed(uint8_t* rdram) {
    return !env_flag("BH_NO_SHOULDER_CAMERA") && shoulder_camera.load(std::memory_order_relaxed) &&
        camera_allowed(rdram) && MEM_BU(0x1A,addr(uint32_t(MEM_W(0,addr(0x80052B34)))))==0;
}
struct CameraClearance {
    uint32_t player=0;
    Vec3 pivot{};
    float fraction=1;
} clearance;

// Sweep a small camera footprint along the orbit, not just its destination:
// both endpoints can be above a ridge while the line between them crosses it.
Vec3 collide_camera(uint8_t* rdram,recomp_context* ctx,Vec3 pivot,Vec3 eye) {
    recomp_context probe=*ctx;
    probe.r29=addr(kStack);
    auto floor=[&](float x,float z) {
        probe.r4=std::clamp(int(x),-32512,32255);
        probe.r5=std::clamp(int(z),-32512,32255);
        func_800B84D0_C7480(rdram,&probe);
        return float(int32_t(probe.r2))/256.0f;
    };
    auto safe=[&](Vec3 p) {
        for (const auto offset : {Vec3{},Vec3{24,0,0},Vec3{-24,0,0},Vec3{0,0,24},Vec3{0,0,-24}})
            if (p.y < floor(p.x+offset.x,p.z+offset.z)+36) return false;
        return true;
    };
    // Invalid/stale follow anchors near a slope must not start underground.
    for (const auto offset : {Vec3{},Vec3{24,0,0},Vec3{-24,0,0},Vec3{0,0,24},Vec3{0,0,-24}})
        pivot.y=std::max(pivot.y,floor(pivot.x+offset.x,pivot.z+offset.z)+38);
    const Vec3 delta=eye-pivot;
    const float distance=length(delta);
    if (!std::isfinite(distance) || distance<1) return pivot;

    probe.r4=int32_t(pivot.x);probe.r5=int32_t(pivot.y);probe.r6=int32_t(pivot.z);
    probe.r7=addr(kScratch);
    MEM_W(0,addr(kScratch))=int32_t(eye.x);
    MEM_W(4,addr(kScratch))=int32_t(eye.y);
    MEM_W(8,addr(kScratch))=int32_t(eye.z);
    MEM_W(0x10,probe.r29)=addr(kScratch+4);MEM_W(0x14,probe.r29)=addr(kScratch+8);
    MEM_W(0x18,probe.r29)=0;MEM_W(0x1C,probe.r29)=4;
    {
        SavedMemory hit_result(rdram,0x8015F9D0,0x10);
        SavedMemory building_hit(rdram,0x80158FE8,4);
        SavedMemory building_query(rdram,0x8015EB80,4);
        func_80126268_135218(rdram,&probe);
    }
    float limit=1;
    if (probe.r2) {
        const Vec3 hit{float(MEM_W(0,addr(kScratch))),float(MEM_W(4,addr(kScratch))),float(MEM_W(8,addr(kScratch)))};
        limit=std::clamp((length(hit-pivot)-24)/distance,0.0f,1.0f);
    }
    const int steps=std::clamp(int(std::ceil(distance*limit/24)),1,256);
    float last=0;
    for (int step=1;step<=steps;++step) {
        const float t=limit*step/steps;
        if (!safe(pivot+delta*t)) {
            float lo=last,hi=t;
            for (int j=0;j<8;++j) {
                const float mid=(lo+hi)*0.5f;
                if (safe(pivot+delta*mid)) lo=mid; else hi=mid;
            }
            limit=lo;break;
        }
        last=t;
    }
    const uint32_t player=MEM_W(0,addr(0x80052B34));
    if (clearance.player!=player || length(clearance.pivot-pivot)>500) clearance.fraction=limit;
    // Shrink immediately; ease back out when the obstacle clears.
    clearance.fraction=std::min(limit,clearance.fraction+(limit-clearance.fraction)*0.18f);
    clearance.player=player;clearance.pivot=pivot;
    const Vec3 result=pivot+delta*clearance.fraction;
    if (trace()) {
        static unsigned reports=0;
        if (++reports%40==0) std::fprintf(stderr,"[bh-video] camera clearance=%.3f eye=%.1f,%.1f,%.1f floor=%.1f\n",
            clearance.fraction,result.x,result.y,result.z,floor(result.x,result.z));
    }
    return result;
}

// This function also builds temporary camera probes. Only its final main-camera
// output is adjusted, after mouse angles have been applied. The game's FOV shake
// runs immediately before this call and is deliberately left alone.
void camera_transform(uint8_t* rdram, recomp_context* ctx) {
    const bool main = ctx->r4 == addr(kCamera) && ctx->r5 == addr(kCamera + 0xC);
    func_80133C9C_142C4C(rdram, ctx);
    if (!main) return;
    if (!camera_allowed(rdram) || cheats::noclip_active()) { shoulder={};clearance={};return; }
    const bool shoulder_view=shoulder_allowed(rdram);
    if (!shoulder_view) {
        shoulder={};
        if (env_flag("BH_NO_CAMERA_COLLISION")) {clearance={};return;}
        Vec3 target=read_vec(rdram,kCamera+0xC), original=read_vec(rdram,kCamera);
        // The cartridge follows near Adam's feet. A chest-height orbit leaves
        // room to look upward before collision contracts it into first person.
        const gpr player=addr(uint32_t(MEM_W(0,addr(0x80052B34))));
        if (MEM_BU(0x1A,player)==0) {
            const float lift=std::max(0.0f,float(MEM_H(2,player))+88-target.y);
            target.y+=lift;original.y+=lift;
        }
        const Vec3 direction=target-original;
        const Vec3 eye=collide_camera(rdram,ctx,target,original);
        write_vec(rdram,kCamera,eye);
        // The orbit contracts along its sight line, retaining the mouse pitch.
        const float distance=length(direction);
        if (distance>1) write_vec(rdram,kCamera+0xC,eye+direction*(std::max(length(target-eye),1.0f)/distance));
        return;
    }

    const uint32_t player = MEM_W(0, addr(0x80052B34));
    const Vec3 position{float(MEM_H(0,addr(player))), float(MEM_H(2,addr(player))), float(MEM_H(4,addr(player)))};
    const float traveled = length(position - shoulder.previous);
    const float yaw = MEM_H(0x48,addr(kCamera)) * float(kTau / 65536.0);
    const float pitch = MEM_H(0x4A,addr(kCamera)) * float(kTau / 65536.0);
    const bool aiming = (MEM_HU(0,addr(0x80047588)) & 0x2010) != 0;
    const Vec3 right{-std::cos(yaw), 0, std::sin(yaw)};
    const Vec3 forward{std::sin(yaw)*std::cos(pitch), -std::sin(pitch), std::cos(yaw)*std::cos(pitch)};
    const Vec3 desired = position + Vec3{0,72,0} + right * 32.0f;
    if (shoulder.player != player || traveled > 500) {
        shoulder.target = read_vec(rdram,kCamera+0xC);
        shoulder.distance = MEM_H(0x4E,addr(kCamera));
        shoulder.blend = 0;
        shoulder.stride = 0;
    } else {
        shoulder.stride = std::fmod(shoulder.stride + traveled * float(kTau / 88.0), float(kTau));
    }
    shoulder.player = player;
    shoulder.previous = position;
    shoulder.blend = std::min(1.0f, shoulder.blend + 0.125f);
    shoulder.target = shoulder.target + (desired - shoulder.target) * 0.32f;
    shoulder.distance += ((aiming ? 160.0f : 210.0f) - shoulder.distance) * 0.2f;
    // Subtle gait sway fades out when stopped; it does not rotate the aim ray.
    const float sway = std::min(traveled / 3.0f, 1.0f) * (aiming ? 0.6f : 1.2f);
    const Vec3 target = shoulder.target + Vec3{0, std::sin(shoulder.stride*2)*sway, 0};
    const Vec3 native_eye = read_vec(rdram,kCamera);
    Vec3 eye = native_eye + (target - forward*shoulder.distance - native_eye) * shoulder.blend;
    const Vec3 pivot = position + Vec3{0,72,0};

    if (!env_flag("BH_NO_CAMERA_COLLISION")) eye=collide_camera(rdram,ctx,pivot,eye);
    write_vec(rdram,kCamera,eye);
    // Parallel aim direction, including after collision, keeps the gun's ray
    // and the native projected reticle aligned; offset creates real parallax.
    write_vec(rdram,kCamera+0xC,eye + forward*shoulder.distance);
    static unsigned reports = 0;
    if (trace() && ++reports % 40 == 0) {
        std::fprintf(stderr,"[bh-video] shoulder eye=%.1f,%.1f,%.1f distance=%.1f blend=%.2f shake=%.2f\n",
            eye.x,eye.y,eye.z,shoulder.distance,shoulder.blend,read_float(rdram,0x8016016C));
    }
}
} // namespace

void set_disable_lod(bool enabled) {
    disable_lod = enabled;
    RT64_SetPortDisableLOD(high_detail());
}
void set_draw_distance(double percent) {
    if (std::isfinite(percent)) distance_scale = std::clamp(percent / 100.0,1.0,32.0);
}
void set_object_draw_distance(double percent) {
    if(std::isfinite(percent)) object_scale=percent<=0 ? 0.0 : std::clamp(percent/100.0,1.0,10.0);
}
void set_shoulder_camera(bool enabled) { shoulder_camera = enabled; }
void install() {
    bh::hd::install_renderer();
    RT64_SetPortDisableLOD(high_detail());
    recomp::overlays::add_loaded_function(int32_t(0x8001E590), perspective);
    recomp::overlays::add_loaded_function(int32_t(0x800039D0), building_matrix);
    recomp::overlays::add_loaded_function(int32_t(0x8000F368), frame_setup);
}
void state_restored() {
    bh::sky::reset();bh::hd::reset();for(auto& cell:scenery)cell={};shoulder={};clearance={};
}
void overlay_loaded(size_t id) {
    if (id <= 2) { bh::sky::reset();outside = id == 1; bh::hd::reset(); for(auto& cell:scenery) cell={}; }
    if (id != 1) return;
    shoulder = {};clearance={};
    recomp::overlays::add_loaded_function(int32_t(0x8010065C), vehicles);
    recomp::overlays::add_loaded_function(int32_t(0x80101C14), object_pass<func_80101C14_110BC4>);
    recomp::overlays::add_loaded_function(int32_t(0x800B93AC), object_cull);
    recomp::overlays::add_loaded_function(int32_t(0x801365E0), signs);
    recomp::overlays::add_loaded_function(int32_t(0x8012D700), sign_interaction);
    recomp::overlays::add_loaded_function(int32_t(0x800A70B8), object_pass<func_800A70B8_B6068>);
    recomp::overlays::add_loaded_function(int32_t(0x800BD360), gates);
    recomp::overlays::add_loaded_function(int32_t(0x800BB5E0), shields);
    recomp::overlays::add_loaded_function(int32_t(0x800BB3D0), shield_clip);
    recomp::overlays::add_loaded_function(int32_t(0x8007C044), complex_objects);
    recomp::overlays::add_loaded_function(int32_t(0x80133C9C), camera_transform);
    recomp::overlays::add_loaded_function(int32_t(0x80071228), world_draw);
    recomp::overlays::add_loaded_function(int32_t(0x80070FB8), world_fog);
    recomp::overlays::add_loaded_function(int32_t(0x800B9DB8), terrain);
    recomp::overlays::add_loaded_function(int32_t(0x800B9AC8), terrain_effects);
    recomp::overlays::add_loaded_function(int32_t(0x800B9228), terrain_point_cull);
    recomp::overlays::add_loaded_function(int32_t(0x80118774), buildings);
    recomp::overlays::add_loaded_function(int32_t(0x800BA5B0), water);
    recomp::overlays::add_loaded_function(int32_t(0x800BA52C), water_alpha);
    recomp::overlays::add_loaded_function(int32_t(0x8007764C), trees);
}
} // namespace bh::video
