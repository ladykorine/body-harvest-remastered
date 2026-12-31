#pragma once
#include <algorithm>
#include <array>
#include <cmath>
namespace bh::lines {
using Point=std::array<float,4>;
struct Ribbon { std::array<Point,4> vertices{};float start=0,end=1; };
inline bool ribbon(Point a,Point b,float sx,float sy,unsigned width,Ribbon& out) {
    for(float v:a)if(!std::isfinite(v))return false;
    for(float v:b)if(!std::isfinite(v))return false;
    if(!(sx>0 && sy>0))return false;
    float lo=0,hi=1;
    auto plane=[&](float p,float q){
        if(p<0 && q<0)return false;
        if(p<0)lo=std::max(lo,p/(p-q));
        if(q<0)hi=std::min(hi,p/(p-q));
        return lo<=hi;
    };
    // Clip before perspective division: a beam behind the eye must never
    // produce a screen-spanning triangle or an unbounded ribbon width.
    if(!plane(a[3]-.001f,b[3]-.001f) || !plane(a[2]+a[3],b[2]+b[3]) ||
       !plane(a[3]-a[2],b[3]-b[2]))return false;
    Point p{},q{};
    for(int i=0;i<4;++i){p[i]=a[i]+(b[i]-a[i])*lo;q[i]=a[i]+(b[i]-a[i])*hi;}
    const float dx=(q[0]/q[3]-p[0]/p[3])*sx;
    const float dy=-(q[1]/q[3]-p[1]/p[3])*sy;
    const float length=std::hypot(dx,dy),half=.75f+.25f*width;
    const float nx=length>.001f ? -dy/length*half : half;
    const float ny=length>.001f ? dx/length*half : 0;
    out.start=lo;out.end=hi;
    out.vertices={p,p,q,q};
    for(int i=0;i<4;++i){
        auto& v=out.vertices[i];const float side=(i&1)?1.0f:-1.0f;
        v[0]+=side*nx*v[3]/sx;v[1]-=side*ny*v[3]/sy;
        // End-on tracers retain a visible square cap.
        if(length<=.001f)v[1]+=((i<2)?-half:half)*v[3]/sy;
    }
    return true;
}
}
