#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <vector>
namespace bh::indoor {
struct Vec {
    float x=0,y=0,z=0;
    Vec operator+(Vec b)const{return {x+b.x,y+b.y,z+b.z};}
    Vec operator-(Vec b)const{return {x-b.x,y-b.y,z-b.z};}
    Vec operator*(float s)const{return {x*s,y*s,z*s};}
};
inline float dot(Vec a,Vec b){return a.x*b.x+a.y*b.y+a.z*b.z;}
inline Vec cross(Vec a,Vec b){return {a.y*b.z-a.z*b.y,a.z*b.x-a.x*b.z,a.x*b.y-a.y*b.x};}
inline float length(Vec a){return std::sqrt(dot(a,a));}
struct Triangle {Vec a,b,c;};
inline float edge_distance(Vec p,Vec a,Vec b){
    const Vec v=b-a;const float d=dot(v,v);
    return length(p-(a+v*(d>0?std::clamp(dot(p-a,v)/d,0.0f,1.0f):0)));
}
inline float distance(Vec p,const Triangle& t){
    const Vec n=cross(t.b-t.a,t.c-t.a);const float nn=dot(n,n);
    if(nn>1e-8f){
        const Vec q=p-n*(dot(p-t.a,n)/nn);
        if(dot(cross(t.b-t.a,q-t.a),n)>=0 && dot(cross(t.c-t.b,q-t.b),n)>=0 && dot(cross(t.a-t.c,q-t.c),n)>=0)
            return std::abs(dot(p-t.a,n))/std::sqrt(nn);
    }
    return std::min({edge_distance(p,t.a,t.b),edge_distance(p,t.b,t.c),edge_distance(p,t.c,t.a)});
}
// Conservative advancement of a sphere, including edge/corner contacts. The
// distance to a triangle is 1-Lipschitz: a step shorter than clearance cannot
// tunnel through thin walls, floors or ceilings at any camera rotation speed.
inline Vec sweep(Vec start,Vec end,const std::vector<Triangle>& mesh,float radius=8){
    const Vec delta=end-start;const float travel=length(delta);if(travel<0.001f)return start;
    float limit=1;
    for(const auto& triangle:mesh){
        float t=0;
        for(int step=0;step<128 && t<limit;++step){
            const float clearance=distance(start+delta*t,triangle)-radius;
            if(clearance<=0.02f){limit=t;break;}
            const float advance=clearance/travel;
            if(t+advance>=limit)break;
            t+=advance*0.95f;
            if(step==127)limit=std::min(limit,t); // fail closed if convergence is slow
        }
    }
    return start+delta*std::max(0.0f,limit-0.002f);
}
inline void box(std::vector<Triangle>& mesh,Vec a,Vec b){
    const std::array<Vec,8> v{{a,{b.x,a.y,a.z},{a.x,b.y,a.z},{b.x,b.y,a.z},
        {a.x,a.y,b.z},{b.x,a.y,b.z},{a.x,b.y,b.z},b}};
    for(auto face:std::array<std::array<int,4>,6>{{{0,1,3,2},{4,6,7,5},{0,4,5,1},{2,3,7,6},{0,2,6,4},{1,5,7,3}}}){
        mesh.push_back({v[face[0]],v[face[1]],v[face[2]]});mesh.push_back({v[face[0]],v[face[2]],v[face[3]]});
    }
}
}
