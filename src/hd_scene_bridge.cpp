#include "bh/frame_stats.h"
// USA cartridge -> immutable host scene. Called only by the game thread.
#include "bh/hd_scene.h"
#include "bh/hd_water.h"
#include "recomp.h"
#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstring>

extern "C" void coss(uint8_t*, recomp_context*);
extern "C" void func_800B1814_C07C4(uint8_t*, recomp_context*);
extern "C" void func_800B2CF0_C1CA0(uint8_t*, recomp_context*);

namespace bh::hd {
namespace {
constexpr uint32_t scratch = 0x807A0000, stack = 0x807AFFE0;
gpr addr(uint32_t p) { return int32_t(p); }
TerrainCache cache;
Samples samples;
std::array<uint16_t,65536> heights;
std::array<uint8_t,0x4400> colors{};
int previous_level = -1;
uint32_t previous_map = 0;
uint64_t generation = 0;
std::shared_ptr<const Frame> latest;
}
void reset() { previous_level = -1; cache.clear(); latest.reset(); }
void emit(uint8_t* rdram, uint32_t native_vertices) {
    static bh::timing::Samples timings;
    bh::timing::Scope timer(timings,"capture");
    if (!enabled()) return;
    const int level = MEM_W(0,addr(0x80047F90));
    const uint32_t map = MEM_W(0,addr(0x8014F8A0));
    if (level < 1 || level > 5 || map < 0x80000400 || map > 0x803E0000) return;
    const auto start = std::chrono::steady_clock::now();
    bool all = level != previous_level || map != previous_map ||
        std::memcmp(colors.data(),rdram+0x260700,colors.size()) != 0;
    if (all) {
        std::memcpy(colors.data(),rdram+0x260700,colors.size());
        previous_level = level; previous_map = map;
    }
    // Changes in the collision map only invalidate affected geometry. Reading
    // these heights does not run terrain effects, AI, spawning or random code.
    auto old_heights = heights;
    for (int i=0;i<65536;++i) heights[i] = MEM_HU(i*2,addr(map)) & 63;
    if (all && native_vertices && std::getenv("BH_HD_TRACE")) {
        double direct=0,transposed=0;unsigned count=0;
        for(int i=0;i<18*18;++i) {
            const auto p=addr(native_vertices+i*16);
            const int x=MEM_H(0,p),z=MEM_H(4,p),y=MEM_H(2,p);
            if (x%256 || z%256) continue;
            const int gx=x/256+128,gz=z/256+128;
            if(gx<0||gx>255||gz<0||gz>255) continue;
            direct+=std::abs(y-int(heights[gz*256+gx])*32);
            transposed+=std::abs(y-int(heights[gx*256+gz])*32);++count;
        }
        if(count) std::fprintf(stderr,"[bh-hd] terrain alignment samples=%u height_error=%.2f transposed_error=%.2f\n",count,direct/count,transposed/count);
    }
    const int water = std::clamp(MEM_W(0,addr(0x80222A70)),0,2048);
    static int old_water = -1;
    if (water != old_water) { all = true; old_water = water; }
    recomp_context call{};
    call.r29 = addr(stack);
    size_t sampled = 0;
    for (int z=0;z<256;++z) for (int x=0;x<256;++x) {
        const int i=z*256+x;
        const std::array<int,5> neighborhood{((z+255)&255)*256+x,z*256+((x+255)&255),i,
            z*256+((x+1)&255),((z+1)&255)*256+x};
        bool dirty = all;
        for (int p : neighborhood) dirty |= heights[p] != old_heights[p];
        const uint16_t tile=MEM_HU(i*2,addr(map));
        unsigned bank=MEM_BU((z/4)*64+x/4,addr(0x8021EA30)) & 15;
        if (tile & 0x8000) bank=(tile & 0x400) ? 1 : 0;
        bank=std::min(bank,11U); // twelve resident 16-texture banks
        const uint16_t material=(bank*16+((tile>>6)&15))*4+((tile>>13)&3);
        samples[i].material=material;
        if (!dirty) continue;
        // Reuse the cartridge's palette and normal-lighting samplers only on
        // cache misses. Both have explicit output buffers, no simulation work.
        call.r4=std::clamp(z,2,253); call.r5=std::clamp(x,2,253); call.r6=addr(scratch);
        func_800B1814_C07C4(rdram,&call);
        for (int n=0;n<5;++n) MEM_B(n,addr(scratch+8))=heights[neighborhood[n]];
        call.r4=addr(scratch+8);call.r5=addr(scratch);call.r6=addr(scratch+16);
        func_800B2CF0_C1CA0(rdram,&call);
        auto& s=samples[i];
        s.height=int(heights[i])*32;
        for (int c=0;c<3;++c) s.color[c]=MEM_BU(c,addr(scratch+16));
        ++sampled;
    }
    if (all && std::getenv("BH_HD_TRACE")) {
        uint64_t rgb[3]{};unsigned black=0;
        for (const auto& sample:samples) {
            for (int c=0;c<3;++c) rgb[c]+=sample.color[c];
            black+=sample.color[0]+sample.color[1]+sample.color[2]==0;
        }
        std::fprintf(stderr,"[bh-hd] palette mean=%.1f,%.1f,%.1f black=%u water=%d\n",rgb[0]/65536.0,rgb[1]/65536.0,rgb[2]/65536.0,black,water);
    }
    const size_t rebuilt=cache.update(samples);
    auto frame=std::make_shared<Frame>();
    frame->generation=++generation;
    frame->terrain=cache.chunks();
    frame->water_height=water; frame->ticks=MEM_W(0,addr(0x80052A8C));
    const int uv_bias=MEM_H(0,addr(0x8013DADC));
    frame->uv_x={(MEM_H(0,addr(0x8013DAD4))*8+uv_bias)/64.0f,
                 (MEM_H(0,addr(0x8013DACC))*8+uv_bias)/64.0f};
    frame->uv_z={(MEM_H(0,addr(0x8013DAD8))*8+uv_bias)/64.0f,
                 (MEM_H(0,addr(0x8013DAD0))*8+uv_bias)/64.0f};
    static const bool smooth_join=[] {const char* v=std::getenv("BH_NO_HD_TERRAIN_JOIN");return !v || !*v || *v=='0';}();
    if(native_vertices && smooth_join) {
        auto& join=frame->join;
        join.x=MEM_H(19*16,addr(native_vertices));join.z=MEM_H(19*16+4,addr(native_vertices));
        join.valid=true;
        for(int z=0;z<16;++z) for(int x=0;x<16;++x) {
            const gpr v=addr(native_vertices+((z+1)*18+x+1)*16);
            const int wx=MEM_H(0,v),wz=MEM_H(4,v),gx=wx/256+128,gz=wz/256+128;
            if(wx!=join.x+x*256 || wz!=join.z+z*256 || gx<0 || gx>255 || gz<0 || gz>255) {join.valid=false;continue;}
            const auto& base=samples[gz*256+gx];auto& correction=join.delta[z*16+x];
            for(int c=0;c<3;++c) correction[c]=MEM_BU(12+c,v)-int(base.color[c]);
            correction[3]=MEM_H(8,v)/64.0f-frame->uv_x[gx&1];
            correction[4]=MEM_H(10,v)/64.0f-frame->uv_z[gz&1];
        }
    }
    if(native_vertices && std::getenv("BH_HD_TERRAIN_TRACE") && generation%100==0) {
        float before=0,after=0,uv=0;
        for(int z=0;z<16;++z) for(int x=0;x<16;++x) {
            const gpr v=addr(native_vertices+((z+1)*18+x+1)*16);
            const int wx=MEM_H(0,v),wz=MEM_H(4,v),gx=wx/256+128,gz=wz/256+128;
            if(gx<0 || gx>255 || gz<0 || gz>255)continue;
            const auto& base=samples[gz*256+gx];const auto d=frame->join.sample(wx,wz);
            for(int c=0;c<3;++c) {
                before=std::max(before,std::abs(float(MEM_BU(12+c,v))-base.color[c]));
                after=std::max(after,std::abs(float(MEM_BU(12+c,v))-base.color[c]-d[c]));
            }
            uv=std::max({uv,std::abs(MEM_H(8,v)/64.0f-frame->uv_x[gx&1]-d[3]),
                std::abs(MEM_H(10,v)/64.0f-frame->uv_z[gz&1]-d[4])});
        }
        std::fprintf(stderr,"[bh-terrain-join] valid=%d rgb_before=%.1f rgb_after=%.1f uv_after=%.3f\n",frame->join.valid,before,after,uv);
    }

    frame->center_x=MEM_H(0,addr(0x80149434));
    frame->center_z=MEM_H(2,addr(0x80149434));
    std::vector<Area> regions;
    for (int stage=0;stage<6;++stage) {
        const uint32_t p=0x80147C30+(level-1)*6*0x18+stage*0x18;
        auto read_region=[&](uint32_t q) -> Region { return {MEM_H(0,addr(q)),MEM_H(2,addr(q)),MEM_H(4,addr(q)),MEM_H(6,addr(q))}; };
        regions.push_back({read_region(p),{read_region(p+8),read_region(p+16)}});
    }
    frame->area_boundaries=boundaries(regions);
    frame->level=level;frame->stage=MEM_W(0,addr(0x80047F94));
    latest=frame;
    const uint32_t token=publish(std::move(frame));
    uint32_t dl=MEM_W(0,addr(0x8005BB2C));
    // Re-establish world coordinates after the native terrain's road pass.
    MEM_W(0,addr(dl))=0x01020040; MEM_W(4,addr(dl))=0x00031160;
    MEM_W(8,addr(dl))=0x00004844; MEM_W(12,addr(dl))=token;
    MEM_W(0,addr(0x8005BB2C))=dl+16;
    if (std::getenv("BH_HD_TRACE") && (rebuilt || generation%100==0))
        std::fprintf(stderr,"[bh-hd] scene=%llu level=%d chunks_rebuilt=%zu samples=%zu capture_ms=%.3f\n",
            (unsigned long long)generation,level,rebuilt,sampled,
            std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-start).count());
}
void emit_water(uint8_t* rdram, uint32_t native_vertices) {
    static const bool disabled=[] {
        const char* value=std::getenv("BH_NO_HD_WATER");
        return value && *value && *value!='0';
    }();
    if (!enabled() || !latest || disabled) return;
    auto frame=std::make_shared<Frame>(*latest);
    frame->water_pass=true;
    const int mode=MEM_W(0,addr(0x80052ADC));
    const gpr view=addr(mode==3 || mode==11 ? 0x80157F44 : 0x80052B24);
    auto snap=[](int v){return (v+(v>0?256:v<0?-256:0))/512*512;};
    frame->center_x=snap(MEM_H(0,view));frame->center_z=snap(MEM_H(2,view));
    frame->ticks=MEM_W(0,addr(0x80052A8C));
    recomp_context call{};call.r29=addr(stack);
    for(int x=-1;x<=1;++x) for(int z=-1;z<=1;++z) {
        call.r4=uint16_t(uint32_t(frame->ticks)*700U+x*0x58AC+z*0x9B14);
        coss(rdram,&call);
        frame->water_cosine[(x+1)*3+z+1]=int16_t(call.r2);
    }
    if(native_vertices && std::getenv("BH_HD_WATER_TRACE")) {
        unsigned compared=0;int error=0;
        for(int i=0;i<81;++i) {
            const gpr v=addr(native_vertices+i*16);
            const int x=MEM_H(0,v),y=MEM_H(2,v),z=MEM_H(4,v);
            const int gx=x/256+128,gz=z/256+128;
            if(gx<0 || gx>255 || gz<0 || gz>255) continue;
            const int expected=water_surface_y(x,z,frame->center_z,samples[gz*256+gx].height,
                frame->water_height,frame->water_cosine);
            error=std::max(error,std::abs(expected-y));++compared;
        }
        if(error || frame->generation%40==0) std::fprintf(stderr,
            "[bh-water] vertices=%u max_height_error=%d center=%d,%d tick=%d\n",
            compared,error,frame->center_x,frame->center_z,frame->ticks);
    }
    uint32_t dl=MEM_W(0,addr(0x8005BB2C));
    MEM_W(0,addr(dl))=0x4844;MEM_W(4,addr(dl))=publish(std::move(frame));
    MEM_W(0,addr(0x8005BB2C))=dl+8;
}
} // namespace bh::hd
