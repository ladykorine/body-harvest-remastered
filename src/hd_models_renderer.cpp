// Skinned character geometry enters the same RT64 depth/fog/interpolation path
// as the native actor. Immutable matrices were copied on the game thread.
#include "bh/hd_models.h"
#if defined(_WIN32)
#include <unknwn.h>
#include <objidl.h>
#endif
#include "hle/rt64_state.h"
#include "hle/rt64_rsp.h"
#include "hle/rt64_rdp.h"
#include "gbi/rt64_f3d.h"
#include <algorithm>
#include <cmath>

namespace bh::models {
void render(RT64::State* state,uint32_t token){
    const auto frame=consume(token);if(!frame)return;
    const auto vertices=skin(*frame);const auto& source=mesh(frame->model);
    const auto palette=materials(frame->model);
    auto& rsp=*state->rsp;auto& rdp=*state->rdp;
    state->flush();
    const auto geometry=rsp.geometryModeStack[rsp.geometryModeStackSize-1];
    const auto texture=rsp.textureState;
    const auto mode=rsp.otherModeStack[rsp.otherModeStackSize-1];
    const auto combine=rdp.colorCombinerStack[rdp.colorCombinerStackSize-1];
    const auto saved_tile=rdp.tiles[0];const auto saved_hash=rdp.tileReplacementHashes[0];
    // Keep world depth, fog and damage flashes. Lighting is a soft retro key,
    // with unshaded lens/signal materials preserving their emissive response.
    rsp.clearGeometryMode(~0U);
    rsp.setGeometryMode(1U|G_SHADE|rsp.shadingSmoothMask|(geometry&G_FOG));
    rsp.setTexture(0,0,true,0xFFFF,0xFFFF);
    // TEXEL0 * SHADE in cycle 0; COMBINED passthrough in cycle 1.
    rdp.setCombine((uint64_t(0xFFFFF838)<<32)|0x00127FFF);
    rsp.setOtherModeH(32,0,(mode.H&~((3U<<12)|(3U<<14)|(1U<<16)|(3U<<17)|(3U<<20)))|(2U<<12)|(1U<<20));
    rsp.setVertexCommon<true,sizeof(RT64::RSP::Vertex)>(0,0,0);
    auto& data=state->ext.workloadQueue->workloads[state->ext.workloadQueue->writeCursor].drawData;
    const auto& vp=rsp.viewportStack[rsp.viewportStackSize-1];
    for(const auto& batch:source.batches){
        const auto& mat=palette[batch.material];
        rdp.setTile(0,0,2,8,0,0,mat.clamp?2:0,mat.clamp?2:0,5,5,0,0);
        rdp.setTileSize(0,0,0,31*4,31*4);
        rdp.setTileReplacementHash(0,mat.hash);
        // A virtual 32x32 tile selects the full-resolution authored PNG.
        // No texture pixels are squeezed through the N64's 4 KB TMEM.
        const uint32_t base=data.vertexCount();
        // Each glTF primitive has a contiguous block of material-local vertices.
        // Upload a shared point once, including its own UVs and material lighting.
        const auto indices = source.indices.subspan(batch.first, batch.count);
        const auto [first, last] = std::minmax_element(indices.begin(), indices.end());
        for (uint32_t index=*first; index<=*last; ++index) {
            const auto& v=vertices[index];
            const auto& uv=source.vertices[index].uv;
            const float light=mat.emissive?1.f:std::clamp(.70f+.30f*(v.n[0]*-.30f+v.n[1]*.65f+v.n[2]*.70f),.42f,1.f);
            const auto shade=uint8_t(std::lround(light*255));
            data.posFloats.insert(data.posFloats.end(),v.p.begin(),v.p.end());
            data.velFloats.insert(data.velFloats.end(),{0,0,0});
            data.tcFloats.insert(data.tcFloats.end(),{uv[0]*32,uv[1]*32});
            data.tcVelFloats.insert(data.tcVelFloats.end(),{0,0});
            data.normColBytes.insert(data.normColBytes.end(),{shade,shade,shade,255});
            data.viewProjIndices.push_back(rsp.curViewProjIndex);data.worldIndices.push_back(rsp.curTransformIndex);
            data.fogIndices.push_back(rsp.curFogIndex);data.lightIndices.push_back(0);data.lightCounts.push_back(0);data.lookAtIndices.push_back(0);
            const auto p=hlslpp::mul(hlslpp::float4(v.p[0],v.p[1],v.p[2],1),rsp.modelViewProjMatrix);
            data.posTransformed.push_back(p);
            const float w=std::abs(float(p.w))<.0001f?.0001f:float(p.w);
            auto screen=p.xyz/hlslpp::float3(w,-w,w)*vp.scale+vp.translate;
            data.posScreen.push_back(hlslpp::clamp(screen,hlslpp::float3(-1000000),hlslpp::float3(1000000)));
        }
        for (size_t i=0; i<indices.size(); i+=3) {
            rsp.drawIndexedTri(base+(indices[i]-*first), base+(indices[i+1]-*first),
                               base+(indices[i+2]-*first), true);
        }
    }
    state->flush();
    rdp.setTile(0,saved_tile.fmt,saved_tile.siz,saved_tile.line,saved_tile.tmem,saved_tile.palette,saved_tile.cmt,saved_tile.cms,saved_tile.maskt,saved_tile.masks,saved_tile.shiftt,saved_tile.shifts);
    rdp.setTileSize(0,saved_tile.uls,saved_tile.ult,saved_tile.lrs,saved_tile.lrt);rdp.setTileReplacementHash(0,saved_hash);
    rsp.clearGeometryMode(~0U);rsp.setGeometryMode(geometry);rsp.textureState=texture;
    rsp.setOtherModeH(32,0,mode.H);rsp.setOtherModeL(32,0,mode.L);
    rdp.setCombine((uint64_t(combine.H)<<32)|combine.L);
}
}
