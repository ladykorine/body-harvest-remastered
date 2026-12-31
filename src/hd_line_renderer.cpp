// L3DEX 1.x lines, expanded into depth-tested ribbons in the normal RSP path.
// Only visuals change: projectile positions, hitboxes and lifetime stay native.
#include "bh/line_geometry.h"
#if defined(_WIN32)
#include <unknwn.h>
#include <objidl.h>
#endif
#include "hle/rt64_state.h"
#include "hle/rt64_rsp.h"
#include <cstdio>
#include <cstdlib>
extern "C" void RT64_DrawPortLine(RT64::State* state,unsigned a,unsigned b,unsigned width) {
    auto& rsp=*state->rsp;
    if(a>=RSP_MAX_VERTICES || b>=RSP_MAX_VERTICES)return;
    auto& data=state->ext.workloadQueue->workloads[state->ext.workloadQueue->writeCursor].drawData;
    const unsigned ia=rsp.indices[a],ib=rsp.indices[b];
    if(ia>=data.vertexCount() || ib>=data.vertexCount())return;
    if(data.worldIndices[ia]!=data.worldIndices[ib] || data.viewProjIndices[ia]!=data.viewProjIndices[ib])return;
    const auto pa=data.posTransformed[ia],pb=data.posTransformed[ib];
    const auto vp=rsp.viewportStack[rsp.viewportStackSize-1];
    bh::lines::Ribbon line;
    if(!bh::lines::ribbon({pa.x,pa.y,pa.z,pa.w},{pb.x,pb.y,pb.z,pb.w},vp.scale.x,vp.scale.y,width,line))return;
    const auto inverse=hlslpp::inverse(rsp.modelViewProjMatrix);
    std::array<hlslpp::float3,4> object;
    for(int i=0;i<4;++i){
        const auto& v=line.vertices[i];
        const auto p=hlslpp::mul(hlslpp::float4(v[0],v[1],v[2],v[3]),inverse);
        if(!std::isfinite(float(p.w)) || std::abs(float(p.w))<1e-8f)return;
        object[i]=p.xyz/p.w;
        for(int c=0;c<3;++c)if(!std::isfinite(float(object[i][c])))return;
    }
    const unsigned base=data.vertexCount();
    for(int i=0;i<4;++i){
        const auto p=object[i];const float t=i<2?line.start:line.end;
        data.posFloats.insert(data.posFloats.end(),{p.x,p.y,p.z});
        data.velFloats.insert(data.velFloats.end(),{0,0,0});
        for(int c=0;c<2;++c)data.tcFloats.push_back(data.tcFloats[ia*2+c]*(1-t)+data.tcFloats[ib*2+c]*t);
        data.tcVelFloats.insert(data.tcVelFloats.end(),{0,0});
        for(int c=0;c<4;++c)data.normColBytes.push_back(uint8_t(data.normColBytes[ia*4+c]*(1-t)+data.normColBytes[ib*4+c]*t));
        data.viewProjIndices.push_back(data.viewProjIndices[ia]);data.worldIndices.push_back(data.worldIndices[ia]);
        data.fogIndices.push_back(data.fogIndices[ia]);data.lightIndices.push_back(data.lightIndices[ia]);
        data.lightCounts.push_back(data.lightCounts[ia]);data.lookAtIndices.push_back(data.lookAtIndices[ia]);
        const auto& v=line.vertices[i];const hlslpp::float4 clip(v[0],v[1],v[2],v[3]);
        data.posTransformed.push_back(clip);
        data.posScreen.push_back((clip.xyz/hlslpp::float3(clip.w,-clip.w,clip.w))*vp.scale+vp.translate);
    }
    rsp.used[a]=rsp.used[b]=true;
    const uint32_t geometry=rsp.geometryModeStack[rsp.geometryModeStackSize-1];
    rsp.clearGeometryMode(rsp.cullBothMask);
    rsp.drawIndexedTri(base,base+2,base+1,true);rsp.drawIndexedTri(base+1,base+2,base+3,true);
    rsp.setGeometryMode(geometry);
    if(std::getenv("BH_LINE_TRACE")){
        static std::array<unsigned,257> reports{};
        // The yellow hitscan tracer also uses width zero. Give it a separate
        // counter so the aiming reticle cannot consume its diagnostic budget.
        const bool yellow=width==0 && data.normColBytes[ia*4]>60 &&
            data.normColBytes[ia*4+1]>30 && data.normColBytes[ia*4+2]<20;
        if(reports[yellow?256:(width&255)]++<8)
            std::fprintf(stderr,"[bh-line] vertices=%u,%u width=%.1f pixels clip_w=%.1f,%.1f yellow=%d\n",
                a,b,1.5+.5*width,float(pa.w),float(pb.w),yellow);
    }
}
