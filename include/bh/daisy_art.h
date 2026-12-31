#pragma once
#include "recomp.h"
#include <array>
#include <cstdlib>

// Original code only: the meshes/textures are read from the user's USA ROM.
namespace bh::daisy::art {
constexpr uint32_t source_first=0xF9A0, source_size=0x10308-source_first;
constexpr uint32_t source_offset=0x8000;
constexpr uint32_t offset(uint32_t source){return source_offset+source-source_first;}
constexpr uint32_t head=offset(0x10120), hair=offset(0xFDC8);
constexpr uint32_t head_size=0x1E8, head_combine=0xD8;
// Align the ship head's chin, crown and rear jaw with the full-body neck.
constexpr std::array<int,3> head_bind={4,27,5};
static_assert(source_offset+source_size<0xDA00);

inline void build(uint8_t* rdram,uint32_t bank){
    auto a=[](uint32_t p)->gpr{return int32_t(p);};
    // Relocate only the ship's head and hair. Keep the original full-body
    // torso, neck and limbs; no seated-body geometry is copied or adapted.
    for(uint32_t first:{0x10120u,0xFDC8u}){
        for(uint32_t p=first;;p+=8){
            const uint32_t at=bank+offset(p),w0=MEM_W(0,a(at)),w1=MEM_W(4,a(at));
            const unsigned op=w0>>24;
            if((op==4 || op==0xFD) && (w1>>24)==5){
                const uint32_t target=w1&0xFFFFFF;
                if(target<source_first || target>=source_first+source_size)std::abort();
                MEM_W(4,a(at))=(bank&0xFFFFFF)+offset(target);
                if(op==4 && first==0xFDC8){
                    // The seated skeleton's extra hair joint has a static
                    // attachment (0,-11,-15); fold it into the head bone.
                    for(unsigned i=0;i<((w0>>10)&63);++i){
                        const auto v=a(bank+offset(target)+i*16);
                        MEM_H(2,v)-=11;MEM_H(4,v)-=15;
                    }
                }
            }
            if(w0==0xFC127E24 && w1==0xFFFFF9FC){
                MEM_W(0,a(at))=0xFC127FFF;MEM_W(4,a(at))=0xFFFFF838;
            }
            if(op==0xB8)break;
            if(p>=0x10308)std::abort();
        }
    }

}
}
