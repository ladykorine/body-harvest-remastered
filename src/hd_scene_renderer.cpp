#include "bh/frame_stats.h"
#include "bh/sky.h"
// Host geometry joins RT64's normal depth, fog, transform interpolation and
// raster pipeline. No second renderer, GPU readback or live RDRAM traversal.
#include "bh/hd_scene.h"
#include "bh/hd_models.h"
#include "bh/hd_material.h"
#include "bh/hd_visibility.h"
#include "bh/hd_water.h"
#include "bh/callbacks.h"
#include "ultramodern/config.hpp"
#if defined(_WIN32)
#include <unknwn.h>
#include <objidl.h>
#endif
#include "hle/rt64_state.h"
#include "hle/rt64_rsp.h"
#include "hle/rt64_rdp.h"
#include "gbi/rt64_f3d.h"
#include <algorithm>
#include <bit>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>

extern "C" void RT64_SetPortSceneHook(void (*)(RT64::State*, uint32_t, uint32_t));

namespace bh::hd {
namespace {
bool visible(const Bounds& b, const hlslpp::float4x4& matrix, float horizontal) {
    unsigned outside = 63;
    for (int i=0;i<8;++i) {
        auto p=hlslpp::mul(hlslpp::float4(i&1?b.max_x:b.min_x,i&2?b.max_y:b.min_y,i&4?b.max_z:b.min_z,1),matrix);
        const unsigned mask = clip_mask(p.x,p.y,p.z,p.w,horizontal);
        outside &= mask;
    }
    return outside == 0;
}
void draw(RT64::State* state, uint32_t opcode, uint32_t token) {
    if(opcode==bh::models::opcode) { bh::models::render(state,token);return; }
    if(opcode==0x4848) { bh::sky::render(state,token);return; }
    if (opcode == 0x4846 || opcode == 0x4847) {
        const float value=std::bit_cast<float>(token);
        if (!std::isfinite(value)) return;
        if (opcode == 0x4846) state->rsp->fog.mul=value;
        else state->rsp->fog.offset=value;
        state->rsp->fogChanged=true;
        return;
    }
    const auto frame=consume(token);
    if (!frame) return;
    static bh::timing::Samples timings;
    bh::timing::Scope timer(timings,"host_scene");
    const auto begin=std::chrono::steady_clock::now();
    auto& rsp=*state->rsp;
    auto& rdp=*state->rdp;
    state->flush();
    const auto geometry=rsp.geometryModeStack[rsp.geometryModeStackSize-1];
    const auto texture=rsp.textureState;
    const auto mode=rsp.otherModeStack[rsp.otherModeStackSize-1];
    const auto combine=rdp.colorCombinerStack[rdp.colorCombinerStackSize-1];
    static const bool textured=[] {
        const char* value=std::getenv("BH_NO_HD_TEXTURES");
        return !value || !*value || *value=='0';
    }();
    if (!frame->water_pass) {
        rsp.clearGeometryMode(~0U);
        rsp.setGeometryMode(1U | G_SHADE | G_FOG | rsp.shadingSmoothMask);
        rsp.setTexture(0,0,textured,0x8000,0x8000);
        rdp.setCombine(textured ? kTexturedTerrainCombine : kTerrainCombine);
        rsp.setOtherModeH(32,0,(mode.H & ~(3U<<20) & ~(3U<<14) & ~(1U<<16)) |
            (1U<<20) | (textured ? 2U<<14 : 0));
        rsp.setOtherModeL(32,0,0xC8112078U);
    }
    static const bool static_match=std::getenv("BH_NO_HD_STATIC_MATCH")==nullptr;
    const bool static_terrain=static_match && !frame->water_pass;
    if(static_terrain) {
        rsp.matrixId(G_EX_ID_IGNORE,true,false,false,G_EX_COMPONENT_SKIP,G_EX_COMPONENT_SKIP,
            G_EX_COMPONENT_SKIP,G_EX_COMPONENT_SKIP,G_EX_COMPONENT_SKIP,G_EX_COMPONENT_SKIP,
            G_EX_COMPONENT_SKIP,G_EX_COMPONENT_SKIP,G_EX_COMPONENT_SKIP,G_EX_ORDER_LINEAR,
            G_EX_ASPECT_AUTO,G_EX_EDIT_NONE,false,false);
        rsp.modelViewProjChanged=true;
    }
    rsp.setVertexCommon<true,sizeof(RT64::RSP::Vertex)>(0,0,0);
    auto& data=state->ext.workloadQueue->workloads[state->ext.workloadQueue->writeCursor].drawData;
    const auto& vp=rsp.viewportStack[rsp.viewportStackSize-1];
    auto vertex=[&](const Vertex& v,float u,float t) {
        data.posFloats.insert(data.posFloats.end(),{v.x,v.y,v.z});
        data.velFloats.insert(data.velFloats.end(),{0,0,0});
        data.tcFloats.insert(data.tcFloats.end(),{u,t});
        data.tcVelFloats.insert(data.tcVelFloats.end(),{0,0});
        data.normColBytes.insert(data.normColBytes.end(),{v.r,v.g,v.b,v.a});
        data.viewProjIndices.push_back(rsp.curViewProjIndex);
        data.worldIndices.push_back(rsp.curTransformIndex);
        data.fogIndices.push_back(rsp.curFogIndex);
        data.lightIndices.push_back(0);data.lightCounts.push_back(0);data.lookAtIndices.push_back(0);
        const auto p=hlslpp::mul(hlslpp::float4(v.x,v.y,v.z,1),rsp.modelViewProjMatrix);
        data.posTransformed.push_back(p);
        const float w=std::abs(float(p.w))<0.0001f ? 0.0001f : float(p.w);
        auto screen=(p.xyz/hlslpp::float3(w,-w,w))*vp.scale+vp.translate;
        data.posScreen.push_back(hlslpp::clamp(screen,hlslpp::float3(-1000000),hlslpp::float3(1000000)));
    };
    static const bool native_cull=[] {
        const char* v=std::getenv("BH_NO_HD_WIDE_CULL"); return v && *v && *v!='0';
    }();
    const float horizontal=native_cull ? 1.0f : horizontal_clip_scale(bh::window_aspect(),
        ultramodern::renderer::get_graphics_config().ar_option != ultramodern::renderer::AspectRatio::Original);
    size_t chunks=0,triangles=0;
    if (frame->water_pass) {
        // Native water uses a 512-unit lattice offset by 256. Continue that
        // same lattice, texture period and 20 Hz wave phase over the level.
        auto height=[&](int gx,int gz) {
            gx=std::clamp(gx,0,255);gz=std::clamp(gz,0,255);
            const auto& c=*frame->terrain[(gz/16)*16+gx/16];
            const int width=gx/16==15?16:17;
            return c.vertices[(gz%16)*width+gx%16].y+4;
        };
        auto inside=[&](float x,float z) {
            return x>=frame->center_x-2304 && x<=frame->center_x+1792 &&
                   z>=frame->center_z-2304 && z<=frame->center_z+1792;
        };
        for(int gz=1;gz<255;gz+=2) for(int gx=1;gx<255;gx+=2) {
            const float x=(gx-128)*256,z=(gz-128)*256;
            if(inside(x,z)&&inside(x+512,z+512)) continue;
            if(std::min({height(gx,gz),height(gx+2,gz),height(gx,gz+2),height(gx+2,gz+2)})>frame->water_height+32) continue;
            Bounds bounds{x,float(frame->water_height-220),z,x+512,float(frame->water_height+220),z+512};
            if(!visible(bounds,rsp.modelViewProjMatrix,horizontal)) continue;
            const uint32_t base=data.vertexCount();
            for(int corner=0;corner<4;++corner) {
                const int px=gx+(corner&1)*2,pz=gz+(corner>>1)*2;
                const float wx=(px-128)*256,wz=(pz-128)*256;
                const int y=water_surface_y(int(wx),int(wz),frame->center_z,int(height(px,pz)),
                    frame->water_height,frame->water_cosine);
                vertex({wx,float(y),wz,0,0,0,uint8_t(frame->level==1?200:100)},-wx/16-144,wz/16-112);
            }
            rsp.drawIndexedTri(base,base+2,base+1,true);
            rsp.drawIndexedTri(base+1,base+2,base+3,true);triangles+=2;
        }
    } else {
        struct Quad { const Chunk* chunk; const Cell* cell; };
        std::array<std::vector<Quad>,768> batches;
        for (const auto& chunk : frame->terrain) {
            if (!chunk || !visible(chunk->bounds,rsp.modelViewProjMatrix,horizontal)) continue;
            ++chunks;
            for(const auto& cell:chunk->cells) {
                const auto& a=chunk->vertices[cell.a];const auto& d=chunk->vertices[cell.d];
                auto near=[&](const Vertex& v){return std::abs(v.x-frame->center_x)<1536 && std::abs(v.z-frame->center_z)<1536;};
                if(near(a)&&near(d)) continue;
                batches[cell.material].push_back({chunk.get(),&cell});
            }
        }
        unsigned bankLoaded=~0U,textureLoaded=~0U;
        for(unsigned material=0;material<batches.size();++material) {
            if(batches[material].empty()) continue;
            const unsigned image=material/4,bank=image/16,tile=image%16;
            if(textured) {
                if(bankLoaded!=bank) {
                    rdp.setTextureImage(0,2,1,0x254E80+bank*512);
                    rdp.setTile(7,0,0,0,256,0,0,0,0,0,0,0);
                    rdp.loadTLUT(7,0,0,255*4,0);bankLoaded=bank;
                }
                if(textureLoaded!=image/2) {
                    rdp.setTextureImage(2,2,1,0x224E80+bank*16384+(tile/2)*2048);
                    rdp.setTile(7,2,2,0,0,0,0,0,0,0,0,0);
                    rdp.loadBlock(7,0,0,1023,512);textureLoaded=image/2;
                }
                rdp.setTile(0,2,1,4,(tile&1)*128,0,material&1,(material>>1)&1,5,5,0,0);
                rdp.setTileSize(0,0,0,31*4,63*4);
            }
            for(const auto& q:batches[material]) {
                const auto& c=*q.cell;
                const uint32_t base=data.vertexCount();
                for(uint32_t index:{c.a,c.b,c.c,c.d}) {
                    auto v=q.chunk->vertices[index];
                    float u=frame->uv_x[(int(v.x)/256+128)&1],t=frame->uv_z[(int(v.z)/256+128)&1];
                    if(frame->join.contains(v.x,v.z)) {
                        const auto correction=frame->join.sample(v.x,v.z);
                        v.r=uint8_t(std::clamp(std::lround(v.r+correction[0]),0L,255L));
                        v.g=uint8_t(std::clamp(std::lround(v.g+correction[1]),0L,255L));
                        v.b=uint8_t(std::clamp(std::lround(v.b+correction[2]),0L,255L));
                        u+=correction[3];t+=correction[4];
                    }
                    vertex(v,u,t);
                }
                rsp.drawIndexedTri(base,base+2,base+1,true);
                rsp.drawIndexedTri(base+1,base+2,base+3,true);triangles+=2;
            }
        }
    }
    state->flush();
    if(static_terrain) {rsp.popMatrixId(1,false);rsp.modelViewProjChanged=true;}
    rsp.clearGeometryMode(~0U);rsp.setGeometryMode(geometry);
    rsp.textureState=texture;
    rsp.setOtherModeH(32,0,mode.H);rsp.setOtherModeL(32,0,mode.L);
    rdp.setCombine((uint64_t(combine.H)<<32)|combine.L);
    if (std::getenv("BH_HD_TRACE") && frame->generation%100==0)
        std::fprintf(stderr,"[bh-hd] rendered scene=%llu water=%d chunks=%zu triangles=%zu submit_ms=%.3f\n",
            (unsigned long long)frame->generation,frame->water_pass,chunks,triangles,
            std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-begin).count());
}
}
void install_renderer() { RT64_SetPortSceneHook(draw); }
} // namespace bh::hd
