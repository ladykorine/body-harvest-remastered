#pragma once
#include <algorithm>
#include <array>
#include <cmath>
namespace bh::hd {
// Read-only near-surface corrections, captured after the native terrain pass.
// The stable inner 16x16 lattice excludes the cartridge's moving outer skirt.
struct TerrainJoin {
    bool valid=false;
    float x=0,z=0;
    std::array<std::array<float,5>,256> delta{}; // RGB and texture coordinates
    bool contains(float wx,float wz) const {
        return valid && wx>x-768 && wx<x+18*256 && wz>z-768 && wz<z+18*256;
    }
    std::array<float,5> sample(float wx,float wz) const {
        std::array<float,5> result{};
        if(!valid)return result;
        const float gx=(wx-x)/256,gz=(wz-z)/256;
        const float cx=std::clamp(gx,0.0f,15.0f),cz=std::clamp(gz,0.0f,15.0f);
        const float distance=std::max(std::abs(gx-cx),std::abs(gz-cz));
        if(distance>=3)return result;
        const float t=distance/3,weight=1-t*t*(3-2*t);
        const int ix=std::min(int(cx),14),iz=std::min(int(cz),14);
        const float tx=cx-ix,tz=cz-iz;
        for(int c=0;c<5;++c) {
            const float a=std::lerp(delta[iz*16+ix][c],delta[iz*16+ix+1][c],tx);
            const float b=std::lerp(delta[(iz+1)*16+ix][c],delta[(iz+1)*16+ix+1][c],tx);
            result[c]=std::lerp(a,b,tz)*weight;
        }
        return result;
    }
};
}
