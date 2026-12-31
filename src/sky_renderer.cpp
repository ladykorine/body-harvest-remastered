// The original panorama drawn with one interpolated, screen-space transform.
// Geometry continues beyond the viewport so a newly visible tile never waits
// for the next 20 Hz game update. No per-tile matching or simulation changes.
#include "bh/sky.h"
#include "bh/frame_stats.h"
#if defined(_WIN32)
#include <unknwn.h>
#include <objidl.h>
#endif
#include "hle/rt64_state.h"
#include "hle/rt64_rsp.h"
#include "hle/rt64_rdp.h"
#include "gbi/rt64_f3d.h"
namespace bh::sky {
void render(RT64::State* state,uint32_t token) {
    const auto f=consume(token);if(!f) return;
    static bh::timing::Samples timing;
    bh::timing::Scope timer(timing,"sky");
    auto& rsp=*state->rsp;auto& rdp=*state->rdp;
    // Avoid an unmatched push if a malformed list has exhausted a stack.
    if(rsp.modelMatrixStackSize>=RSP_MATRIX_STACK_SIZE ||
       rsp.projectionMatrixStackSize>=RSP_EXTENDED_STACK_SIZE ||
       rsp.viewportStackSize>=RSP_EXTENDED_STACK_SIZE) return;
    state->flush();
    const auto geometry=rsp.geometryModeStack[rsp.geometryModeStackSize-1];
    const auto texture=rsp.textureState;
    const auto mode=rsp.otherModeStack[rsp.otherModeStackSize-1];
    const auto combine=rdp.colorCombinerStack[rdp.colorCombinerStackSize-1];
    rsp.pushProjectionMatrix();rsp.pushViewport();
    auto& vp=rsp.viewportStack[rsp.viewportStackSize-1];
    vp.scale={160,120,1};vp.translate={160,120,0};
    rsp.extended.viewportOriginStack[rsp.viewportStackSize-1]=G_EX_ORIGIN_NONE;
    rsp.viewportChanged=true;
    const hlslpp::float4x4 projection(1.0f/160,0,0,0, 0,-1.0f/120,0,0,
                                    0,0,1,0, -1,1,0,1);
    const hlslpp::float4x4 model(1,0,0,0, 0,1,0,0, 0,0,1,0, f->x,f->y,0,1);
    rsp.matrixId(G_EX_ID_IGNORE,true,true,false,G_EX_COMPONENT_SKIP,G_EX_COMPONENT_SKIP,
        G_EX_COMPONENT_SKIP,G_EX_COMPONENT_SKIP,G_EX_COMPONENT_SKIP,G_EX_COMPONENT_SKIP,
        G_EX_COMPONENT_SKIP,G_EX_COMPONENT_SKIP,G_EX_COMPONENT_SKIP,G_EX_ORDER_LINEAR,
        G_EX_ASPECT_STRETCH,G_EX_EDIT_NONE,false,false);
    rsp.matrixCommon(projection,0,rsp.projMask|rsp.loadMask);
    rsp.matrixId(f->identity,true,false,true,G_EX_COMPONENT_INTERPOLATE,G_EX_COMPONENT_SKIP,
        G_EX_COMPONENT_SKIP,G_EX_COMPONENT_SKIP,G_EX_COMPONENT_SKIP,G_EX_COMPONENT_SKIP,
        G_EX_COMPONENT_SKIP,G_EX_COMPONENT_SKIP,G_EX_COMPONENT_SKIP,G_EX_ORDER_LINEAR,
        G_EX_ASPECT_STRETCH,G_EX_EDIT_NONE,false,false);
    rsp.matrixCommon(model,0,rsp.loadMask|rsp.pushMask);
    rsp.clearGeometryMode(~0U);rsp.setGeometryMode(G_SHADE|rsp.shadingSmoothMask);
    // One-cycle, bilinear CI8/TLUT, opaque background, no depth/fog/lighting.
    // Orthographic vertices have w=1. Enable perspective texturing to avoid
    // the N64 triangle path's half-UV correction for G_TP_NONE rectangles.
    rsp.setOtherModeH(32,0,kOtherHigh);
    rsp.setOtherModeL(32,0,kOtherLow);
    rsp.setVertexCommon<true,sizeof(RT64::RSP::Vertex)>(0,0,0);
    auto& data=state->ext.workloadQueue->workloads[state->ext.workloadQueue->writeCursor].drawData;
    auto quad=[&](float x0,float y0,float x1,float y1,const std::array<uint8_t,3>& color) {
        const unsigned base=data.vertexCount();
        for(int i=0;i<4;++i) {
            const float x=i&1?x1:x0,y=i&2?y1:y0;
            data.posFloats.insert(data.posFloats.end(),{x,y,0});
            data.velFloats.insert(data.velFloats.end(),{0,0,0});
            data.tcFloats.insert(data.tcFloats.end(),{i&1?32.0f:0.0f,i&2?32.0f:0.0f});
            data.tcVelFloats.insert(data.tcVelFloats.end(),{0,0});
            data.normColBytes.insert(data.normColBytes.end(),{color[0],color[1],color[2],255});
            data.viewProjIndices.push_back(rsp.curViewProjIndex);data.worldIndices.push_back(rsp.curTransformIndex);
            data.fogIndices.push_back(0);data.lightIndices.push_back(0);data.lightCounts.push_back(0);data.lookAtIndices.push_back(0);
            const auto p=hlslpp::mul(hlslpp::float4(x,y,0,1),rsp.modelViewProjMatrix);
            data.posTransformed.push_back(p);
            data.posScreen.push_back((p.xyz/hlslpp::float3(1,-1,1))*vp.scale+vp.translate);
        }
        rsp.drawIndexedTri(base,base+2,base+1,true);rsp.drawIndexedTri(base+1,base+2,base+3,true);
    };
    const float period=f->width*f->scale_x,height=f->height*f->scale_y;
    rsp.setTexture(0,0,0,0x8000,0x8000);
    rdp.setCombine(kShadeCombine); // shade, both cycles
    quad(-f->x-1024,-16384,-f->x+1344,0,f->top);
    quad(-f->x-1024,height,-f->x+1344,16384,f->bottom);
    rsp.setTexture(0,0,1,0x8000,0x8000);
    rdp.setCombine(kDecalCombine); // decal RGBA, both cycles
    rdp.setTextureImage(0,2,1,f->palette);
    rdp.setTile(7,0,0,0,256,0,0,0,0,0,0,0);rdp.loadTLUT(7,0,0,255*4,0);
    const float tile_w=32*f->scale_x,tile_h=32*f->scale_y;
    const int center=int(std::floor(-f->x/period));unsigned tiles=0;
    for(int repeat=center-1;repeat<=center+1;++repeat) {
        for(int col=0;col<10;++col) {
            const float x=repeat*period+col*tile_w;
            // Guard band exceeds the largest interpolated motion (96 px).
            if(x+tile_w+f->x < -128 || x+f->x > 448) continue;
            for(int row=0;row<4;++row) {
                rdp.setTextureImage(2,1,1,f->image+(row*10+col)*1024);
                rdp.setTile(0,2,1,0,0,0,0,0,0,0,0,0);rdp.loadBlock(0,0,0,1023,512);
                rdp.setTile(0,2,1,4,0,0,2,2,0,0,0,0);rdp.setTileSize(0,0,0,124,124);
                quad(x,row*tile_h,x+tile_w,(row+1)*tile_h,{255,255,255});++tiles;
            }
        }
    }
    state->flush();
    rsp.popMatrix(1);rsp.popProjectionMatrix();rsp.popViewport();
    rsp.popMatrixId(1,false);rsp.popMatrixId(1,true);
    rsp.modelViewProjChanged=true;
    rsp.clearGeometryMode(~0U);rsp.setGeometryMode(geometry);
    rsp.textureState=texture;
    rsp.setOtherModeH(32,0,mode.H);rsp.setOtherModeL(32,0,mode.L);
    rdp.setCombine((uint64_t(combine.H)<<32)|combine.L);
    static unsigned reports=0;
    if(std::getenv("BH_SKY_TRACE") && ++reports%100==1)
        std::fprintf(stderr,"[bh-sky] level=%d group=%08x offset=%.2f,%.2f scale=%.2f,%.2f tiles=%u transform=%u\n",
            f->level,f->identity,f->x,f->y,f->scale_x,f->scale_y,tiles,rsp.curTransformIndex);
}
} // namespace bh::sky
