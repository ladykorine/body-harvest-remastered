// Original host-side indoor prototype. The ROM still owns movement, animation,
// search/talk, room events, transitions and collision for Adam.
#include "bh/indoor_controls.h"
#include "bh/daisy.h"
#include "bh/indoor_mesh.h"
#include "bh/mouse_aim.h"
#include "recomp.h"
#include "rt64_extended_gbi.h"
#include <librecomp/overlays.hpp>
#include <atomic>
#include <bit>
#include <cstdio>
#include <cstdlib>
#include <memory>

extern "C" {
void func_80080A38_168AF8(uint8_t*,recomp_context*);
void func_8007FC74_167D34(uint8_t*,recomp_context*);
void func_8007CAA8_164B68(uint8_t*,recomp_context*);
void func_8007568C_15D74C(uint8_t*,recomp_context*);
void func_80074FF0_15D0B0(uint8_t*,recomp_context*);
void func_8007FBD0_167C90(uint8_t*,recomp_context*);
void func_80073A50_15BB10(uint8_t*,recomp_context*);
void func_8007EFD4_167094(uint8_t*,recomp_context*);
}
namespace bh::indoor {
namespace {
constexpr uint32_t player=0x800E6A78,pad=0x80047588,flags=0x800E65A8;
gpr addr(uint32_t p){return int32_t(p);}
float f(uint8_t* rdram,uint32_t p){return std::bit_cast<float>(MEM_W(0,addr(p)));}
void put(uint8_t* rdram,uint32_t p,float v){MEM_W(0,addr(p))=std::bit_cast<int32_t>(v);}
bool inside=false,exploration=false,active=false,initialized=false,projecting=false;
modern_controls::MouseAim look;
std::vector<Triangle> geometry,next_geometry;
Vec last_camera{};
unsigned frames=0,mesh_frames=0;
bool hide_model=false;
bool disabled(){static bool v=std::getenv("BH_NO_INDOOR_EXPLORATION")!=nullptr;return v;}
bool trace(){static bool v=std::getenv("BH_INDOOR_TRACE")!=nullptr;return v;}
bool free_control(uint8_t* rdram){return MEM_W(0,addr(flags))==1;}
// This is the room's sky/backdrop, visible through window holes, not a HUD.
// Its 0..320 orthographic strip otherwise stays in the central 4:3 region.
// Scope RT64 stretch to this projection load; the following native world
// projection resumes AUTO and keeps its ordinary widescreen perspective.
void gradient_aspect(uint8_t* rdram,uint32_t aspect){
    const gpr cursor=addr(0x8005BB2C);
    const uint32_t command=MEM_W(0,cursor);
    auto* out=reinterpret_cast<GfxCommand*>(rdram+(command&0x7FFFFF));
    gEXMatrixGroup(out,G_EX_ID_AUTO,G_EX_INTERPOLATE_SIMPLE,G_EX_NOPUSH,1,
        G_EX_COMPONENT_SKIP,G_EX_COMPONENT_SKIP,G_EX_COMPONENT_SKIP,
        G_EX_COMPONENT_SKIP,G_EX_COMPONENT_SKIP,G_EX_COMPONENT_SKIP,
        G_EX_COMPONENT_SKIP,G_EX_ORDER_AUTO,G_EX_EDIT_NONE,aspect,
        G_EX_COMPONENT_SKIP,G_EX_COMPONENT_SKIP);
    MEM_W(0,cursor)=command+16;
}
void window_gradient(uint8_t* rdram,recomp_context* ctx){
    const gpr cursor=addr(0x8005BB2C);
    const uint32_t command=MEM_W(0,cursor);
    auto* out=reinterpret_cast<GfxCommand*>(rdram+(command&0x7FFFFF));
    gEXEnable(out);MEM_W(0,cursor)=command+8;
    gradient_aspect(rdram,G_EX_ASPECT_STRETCH);
    func_80073A50_15BB10(rdram,ctx);
    gradient_aspect(rdram,G_EX_ASPECT_AUTO);
}

void reset(){exploration=false;active=false;initialized=false;projecting=false;hide_model=false;geometry.clear();next_geometry.clear();}
void camera_reset(uint8_t* rdram,recomp_context* ctx){
    func_8007FBD0_167C90(rdram,ctx);reset();
    MEM_W(0,addr(0x800A0964))=1;
}
// Capture only the two room render passes, using native matrices and animated
// display lists. Neither renderer input nor graphics output is modified.
template<recomp_func_t* original>
void room_draw(uint8_t* rdram,recomp_context* ctx){
    const uint32_t start=MEM_W(0,addr(0x8005BB2C))&0x7FFFFF;
    original(rdram,ctx);
    const uint32_t end=MEM_W(0,addr(0x8005BB2C))&0x7FFFFF;
    const uint32_t root=(MEM_W(0,addr(0x8005BB20))+0x280)&0x7FFFFF;
    if(root>start || start>end || end-root>0x40000)return;
    MeshReader reader(rdram,next_geometry);
    reader.walk(root,start);reader.collect=true;reader.walk(start,end);
    if(trace() && mesh_frames%120==0)std::fprintf(stderr,"[bh-indoor-mesh] root=%x start=%x end=%x budget=%d depth=%d tris=%zu segment1=%x segment6=%x\n",root,start,end,reader.budget,reader.depth,next_geometry.size(),reader.segments[1],reader.segments[6]);
}
void grid_enclosure(uint8_t* rdram,std::vector<Triangle>& mesh){
    const int w=MEM_W(0,addr(0x800E6460))+2,h=MEM_W(0,addr(0x800E6464))+2;
    if(w<3||h<3||w*h>0x132)return;
    for(int z=0;z<h;++z)for(int x=0;x<w;++x){
        if(MEM_BU(z*w+x,addr(0x800E6468))!=255)
            box(mesh,{x*96.0f-96,-16,z*96.0f-96},{x*96.0f,256,z*96.0f});
    }
    // The indoor collision map describes a flat walkable floor. Actual raised
    // floors, low ceilings and furniture also enter through rendered triangles.
    box(mesh,{-192,-16,-192},{float(w*96),0,float(h*96)});
}
void normal_camera(uint8_t* rdram,recomp_context* ctx){
    if(disabled()){func_80080A38_168AF8(rdram,ctx);return;}
    const auto buttons=MEM_HU(0,addr(pad));
    const bool toggle=(buttons&8) && !(MEM_HU(0,addr(0x800475E0))&8) && free_control(rdram);
    if(toggle){exploration=!exploration;initialized=false;}
    // Consume C-up here, so the original alternate camera cannot run. Keep
    // its overhead/exploration flag meaningful to native drawing/event code.
    MEM_H(0,addr(pad))=buttons&~8;
    MEM_W(0,addr(0x800A0964))=exploration?0:1;
    if(!exploration){hide_model=false;func_80080A38_168AF8(rdram,ctx);MEM_H(0,addr(pad))=buttons;return;}
    MEM_H(0,addr(pad))=buttons;
    if(!initialized){look.yaw=MEM_H(0xE,addr(player));look.pitch=-1000;initialized=true;}
    const double yaw=look.heading()*(6.283185307179586/65536.0),pitch=look.elevation()*(6.283185307179586/65536.0);
    const Vec forward{float(std::cos(yaw)*std::cos(pitch)),float(std::sin(pitch)),float(std::sin(yaw)*std::cos(pitch))};
    const Vec right{float(-std::sin(yaw)),0,float(std::cos(yaw))};
    const Vec anchor{f(rdram,player+0x4C)-96,f(rdram,player+0x50)+68,f(rdram,player+0x54)-96};
    std::vector<Triangle> mesh=geometry;grid_enclosure(rdram,mesh);
    projecting=true;
    const Vec desired=anchor-forward*104+right*22+Vec{0,8,0};
    last_camera=sweep(anchor,desired,mesh);
    hide_model=length(last_camera-anchor)<55;
    // Camera yaw is independent of compression against a wall. Native input
    // reads this basis, so W continues to follow the requested view heading.
    MEM_H(0,addr(0x800E73E0))=int16_t(0x4000-look.heading());
    MEM_H(0,addr(0x800E6A74))=look.heading();
    MEM_H(0,addr(0x800E73E4))=-look.elevation();
    const Vec target=anchor+forward*160;
    put(rdram,0x8008DDF4,last_camera.x);put(rdram,0x8008DDF8,last_camera.y);put(rdram,0x8008DDFC,last_camera.z);
    put(rdram,0x800E659C,target.x);put(rdram,0x800E65A0,target.y);put(rdram,0x800E65A4,target.z);
    if(trace() && (++frames%20==0 || toggle))
        std::fprintf(stderr,"[bh-indoor] exploration yaw=%d pitch=%d anchor=%.2f,%.2f,%.2f eye=%.2f,%.2f,%.2f boom=%.2f triangles=%zu flags=%x fov=%.1f\n",look.heading(),look.elevation(),anchor.x,anchor.y,anchor.z,last_camera.x,last_camera.y,last_camera.z,length(last_camera-anchor),geometry.size(),unsigned(MEM_W(0,addr(flags))),field_of_view());
}
void camera_dispatch(uint8_t* rdram,recomp_context* ctx){
    ++mesh_frames;
    geometry.swap(next_geometry);next_geometry.clear();
    // The dispatch calls normal_camera only for the native free-view state.
    // Projection changes are scoped to that same state, never dialogue/scripts.
    const int state=MEM_W(0,addr(flags));const unsigned mode=MEM_BU(0,addr(0x800E73DF));
    projecting=exploration && (state==1 || state==3) && mode==4 && !MEM_W(0,addr(0x800E7398));
    func_8007FC74_167D34(rdram,ctx);
    projecting=false;
    if(MEM_BU(0,addr(0x800E73DF))!=4)hide_model=false;
}
void player_draw(uint8_t* rdram,recomp_context* ctx){
    if(!(exploration && hide_model && MEM_BU(0,addr(0x800E73DF))==4 && free_control(rdram)))
        daisy::player_draw(rdram,ctx,true);
}
void movement(uint8_t* rdram,recomp_context* ctx){
    const bool controlled=exploration && active && free_control(rdram) && ctx->r4==addr(player) && ctx->r5==addr(pad);
    if(controlled)MEM_H(0,addr(0x800E6A74))=look.heading();
    daisy::indoor_movement(rdram,ctx);
}
}
bool available(uint8_t* rdram){
    return inside && !disabled() && MEM_W(0,addr(0x80052ADC))==6 && !MEM_W(0,addr(0x80048188));
}
void sample(uint8_t* rdram,bool input_active,double dx,double dy,float sx,float sy,double sensitivity,bool invert){
    active=input_active && available(rdram) && free_control(rdram);
    if(!active || !exploration || !initialized)return;
    look.move(dx,dy,sensitivity,invert);look.move(sx*35,sy*26,100,invert);
}
void state_restored(){reset();}
bool projection_active(){return projecting && !disabled();}
float field_of_view(){
    static float value=[] {const char* env=std::getenv("BH_INDOOR_FOV");if(!env)return 40.0f;
        char* end=nullptr;const float v=std::strtof(env,&end);return end!=env && !*end && std::isfinite(v)?std::clamp(v,35.0f,55.0f):40.0f;}();
    return value;
}
void overlay_loaded(size_t id){
    if(id<3){inside=id==2;reset();}
    if(id!=2)return;
    if(!std::getenv("BH_NO_INDOOR_WINDOW_GRADIENT"))
        recomp::overlays::add_loaded_function(int32_t(0x80073A50),window_gradient);
    recomp::overlays::add_loaded_function(int32_t(0x8007CAA8),movement);
    recomp::overlays::add_loaded_function(int32_t(0x8007EFD4),player_draw);
    if(disabled())return;
    recomp::overlays::add_loaded_function(int32_t(0x8007FBD0),camera_reset);
    recomp::overlays::add_loaded_function(int32_t(0x8007FC74),camera_dispatch);
    recomp::overlays::add_loaded_function(int32_t(0x80080A38),normal_camera);
    recomp::overlays::add_loaded_function(int32_t(0x8007568C),room_draw<func_8007568C_15D74C>);
    recomp::overlays::add_loaded_function(int32_t(0x80074FF0),room_draw<func_80074FF0_15D0B0>);
}
}
