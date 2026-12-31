// Character identity is a port feature; the native player and mission state
// remain authoritative. Only draw-time poses, model lists and base stats change.
#include "bh/daisy.h"
#include "bh/hd_models.h"
#include "../RecompiledFuncs/daisy_seated_pose.h"
#include "../RecompiledFuncs/adam_seated_pose.h"
#include "bh/daisy_art.h"
#include "librecomp/overlays.hpp"
#include "librecomp/game.hpp"
#include <algorithm>
#include <array>
#include <atomic>
#include <bit>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <set>
#include <string>
#include <vector>

extern "C" {
void func_8010065C_10F60C(uint8_t*,recomp_context*);
void func_800101F0_10DF0(uint8_t*,recomp_context*);
void func_800EF14C_FE0FC(uint8_t*,recomp_context*);
void func_8007EFD4_167094(uint8_t*,recomp_context*);
void func_8007CAA8_164B68(uint8_t*,recomp_context*);
void func_8007B65C_16371C(uint8_t*,recomp_context*);
void func_800788E4_48D94(uint8_t*,recomp_context*);
void func_80078968_48E18(uint8_t*,recomp_context*);
void func_800791A0_49650(uint8_t*,recomp_context*);
void func_80005C5C_685C(uint8_t*,recomp_context*);
void func_80097994_A6944(uint8_t*,recomp_context*);
void func_8000CC3C_D83C(uint8_t*,recomp_context*);
void func_80003064_3C64(uint8_t*,recomp_context*);
void drawText(uint8_t*,recomp_context*);
void func_8000A2B8_AEB8(uint8_t*,recomp_context*);
void func_8000AFDC_BBDC(uint8_t*,recomp_context*);
void func_8000B044_BC44(uint8_t*,recomp_context*);
void func_8000505C_5C5C(uint8_t*,recomp_context*);
void func_8007F8F4_1679B4(uint8_t*,recomp_context*);
void func_8007B124_1631E4(uint8_t*,recomp_context*);
void func_80018D7C_1997C(uint8_t*,recomp_context*);
void func_80017B08_18708(uint8_t*,recomp_context*);
void func_80017CA4_188A4(uint8_t*,recomp_context*);
void func_8001A160_1AD60(uint8_t*,recomp_context*);
void func_80017490_18090(uint8_t*,recomp_context*);
void func_800190D4_19CD4(uint8_t*,recomp_context*);
void func_80017BF8_187F8(uint8_t*,recomp_context*);
}

namespace bh::daisy::voice { void install(); void outdoor_loaded(); }

namespace bh::daisy {
namespace {
using bh::models::Model;
constexpr uint32_t bank=0x80781000, root=0x80000000|player_model, stack=0x8079FFE0, string=0x80797000;
constexpr uint32_t player_pointer=0x80052B34, maximum=0x80257A3A;
constexpr uint32_t adam_root=0x80791400;
constexpr uint32_t map_root=0x80000000|map_player_model, map_head=0x80791A00;
constexpr uint32_t adam_chair_list=0x80792A00, adam_bank=0x80793000;
constexpr uint32_t seated_root=0x80791800, seat_matrix=0x80791C00, chair_list=0x80792000;
// The ROM forearm contains a rigid hand. Position the rotating native prop
// about the contact point inside that hand. The HD field glove uses joint 12.
constexpr uint32_t rom_grip_matrix=seat_matrix+64, bare_player_root=0x80792800;
constexpr std::array<int16_t,3> rom_palm={-10,-34,28};
constexpr std::array<int16_t,3> native_grip={4,-4,8};
constexpr uint32_t weapon_segment=0xBC001806, native_fist_offset=0x1B50;
static_assert(rom_grip_matrix+64<=chair_list && chair_list+0x508<=bare_player_root &&
              bare_player_root+0x200<=adam_chair_list && adam_chair_list+0x508<=adam_bank);
gpr a(uint32_t p){return int32_t(p);}
bool enabled=true, choice=false, loaded=false, menu=false;
size_t overlay=0;
int base_health=0, last_maximum=0;
bool step_active=false, step_scaled=false;
bool companion_call=false, switch_prompt=false, prompt_released=false;
int prompt_action=0, prompt_object=0;
uint16_t prompt_previous=0;
int prompt_flags=0, prompt_mode=6, room=-1;
int dialogue_index=-1;
std::string dialogue_text;
std::array<uint8_t,0x1600> adam_portrait{};
bool portrait_ready=false;
bool adam_loaded=false;
bool chair_loaded=false, drawing_map=false;
bool ship_art=true;
std::shared_ptr<bh::models::Frame> hd_frame;
uint32_t hd_pose=0;
bool hd_captured=false;
Model player_model_variant(){return selected()?Model::DaisyField:Model::AdamField;}
bool player_hd_enabled(uint8_t* rdram,Model model){
    // The stock Black Adam cheat selects its own outfit and display lists.
    return bh::models::enabled(model) && (model!=Model::AdamField || !(MEM_BU(0,a(0x80052ACD))&2));
}
void begin_hd(Model model,uint32_t pose,bh::models::Vec3 offset={}){
    hd_frame=std::make_shared<bh::models::Frame>();hd_frame->model=model;hd_frame->offset=offset;
    hd_frame->local[0]={1,0,0,0,0,1,0,0,0,0,1,0,0,0,0,1};
    hd_pose=pose;hd_captured=false;
}
static_assert(bank>=0x80780040 && bank+0xF8F0<root && adam_bank+0x3400<string && stack<0x807A0000);
static_assert(root+0x200==map_root && map_root+0x200==adam_root && map_head+art::head_size<seat_matrix);
std::atomic_int test_request{0};
float get(uint8_t* rdram,uint32_t p){return std::bit_cast<float>(MEM_W(0,a(p)));}
void put(uint8_t* rdram,uint32_t p,float f){MEM_W(0,a(p))=std::bit_cast<int32_t>(f);}
recomp_context call_context(const recomp_context* ctx){auto c=*ctx;c.r29=a(stack);return c;}
bool player_valid(uint32_t p){return p>=0x8004DCD0 && p<0x80050AD0 && (p-0x8004DCD0)%0x5C==0;}

// This table describes correspondence, not ROM content. Daisy's extra hair
// joint is baked into its own vertices; her right forearm includes the hand.
constexpr std::array<int,16> daisy_joint={0,1,2,3,4,5,6,7,8,9,14,15,0,11,12,13};
void load_assets(uint8_t* rdram,const recomp_context* ctx){
    if(loaded)return;
    auto c=call_context(ctx);c.r4=a(bank);c.r5=0x8E4090;c.r6=0xF7C0;
    func_800101F0_10DF0(rdram,&c);
    ship_art=std::getenv("BH_NO_DAISY_SHIP_ART")==nullptr;
    c=call_context(ctx);c.r4=a(bank+0xF800);c.r5=0x186498;c.r6=15*16;
    func_800101F0_10DF0(rdram,&c);
    std::set<uint32_t> visited, hair_vertices;
    auto relocate=[&](auto&& self,uint32_t offset,bool hair)->void {
        if(!visited.insert(offset).second)return;
        for(uint32_t at=offset;at+8<=0xF7C0;at+=8){
            const uint32_t w0=MEM_W(0,a(bank+at)), w1=MEM_W(4,a(bank+at));
            const auto op=w0>>24;
            if(ship_art && op==0xFA && w1==0xFFA084FF)MEM_W(4,a(bank+at))=0xFAB073FF;
            if(w0==0xFC127E24 && w1==0xFFFFF9FC){
                // Daisy's NPC face repeats TEXEL0 * SHADE in both cycles.
                // In the player's two-cycle pass, cycle 1's TEXEL0 samples
                // the next tile (not her face). Keep the textured first
                // cycle and pass COMBINED through the second, like Adam.
                MEM_W(0,a(bank+at))=0xFC127FFF;
                MEM_W(4,a(bank+at))=0xFFFFF838;
            }
            if((op==4||op==6||op==0xFD) && (w1>>24)==0xD){
                const uint32_t target=w1&0xFFFFFF;
                if(target>=0xF7C0)std::abort();
                MEM_W(4,a(bank+at))=(bank&0xFFFFFF)+target;
                if(op==6)self(self,target,hair);
                if(op==4 && hair){
                    const unsigned count=(w0>>10)&63;
                    for(unsigned i=0;i<count;++i){
                        const uint32_t v=target+i*16;
                        if(hair_vertices.insert(v).second)MEM_H(4,a(bank+v))-=14;
                    }
                }
            }
            if(op==0xB8 || (op==6 && (w0&0x10000)))break;
        }
    };
    // Visit hair first so its one static attachment translation is retained.
    relocate(relocate,0xEE20,true);relocate(relocate,0xF650,false);
    if(ship_art){
        c=call_context(ctx);c.r4=a(bank+art::source_offset);c.r5=0x791C20+art::source_first;c.r6=art::source_size;
        func_800101F0_10DF0(rdram,&c);art::build(rdram,bank);
    }
    // The map draws in one cycle. Keep its original face combiner in a
    // separate, immutable head list so queued world/map frames cannot race.
    const uint32_t head=ship_art?art::head:0xEBF0,combine=ship_art?art::head_combine:0xA8;
    std::memcpy(rdram+(map_head&0xFFFFFF),rdram+((bank+head)&0xFFFFFF),ship_art?art::head_size:0x1E0);
    MEM_W(combine,a(map_head))=0xFC127E24;MEM_W(combine+4,a(map_head))=0xFFFFF9FC;
    // Align the palm reference in the original weapon meshes with the rigid
    // ROM glove. This immutable matrix is also safe on queued map frames.
    for(int i=0;i<64;i+=4) MEM_W(i,a(rom_grip_matrix))=0;
    for(int i:{0,5,10,15}) MEM_H(i*2,a(rom_grip_matrix))=1;
    for(int axis=0;axis<3;++axis) MEM_H(24+axis*2,a(rom_grip_matrix))=-native_grip[axis];
    uint32_t out=root;
    auto emit=[&](uint32_t x,uint32_t y){MEM_W(0,a(out))=x;MEM_W(4,a(out))=y;out+=8;};
    emit(0xE7000000,0);emit(0xFC323864,0xFF73FFFF);
    auto bone=[&](int j,uint32_t part){emit(0x01040040,0x07000000+(j-1)*64);if(part)emit(0x06000000,(bank&0xFFFFFF)+part);};
    auto pop=[&](int n){while(n--)emit(0xBD000000,0);};
    bone(1,0xDC20);bone(2,0xDDD8);bone(3,0xDEC8);pop(3);
    bone(4,0xE098);bone(5,0xE210);bone(6,0xE2E8);pop(3);
    // Retain the proven full-body torso/neck and their original limb joins.
    bone(7,0xE688);bone(8,0xE868);bone(9,head);
    emit(0x06000000,(bank&0xFFFFFF)+(ship_art?art::hair:0xEE20));pop(2);
    bone(10,0xF388);bone(11,0xF588);bone(12,0);
    emit(0x01040040,0x070003C0);
    emit(0x01000040,rom_grip_matrix&0xFFFFFF);
    // Native gun lists draw solid stocks before specifying a combiner of
    // their own. Reproduce the material left by Adam's right-hand list.
    emit(0xE7000000,0);emit(0xBB000000,0x80008000);emit(0xFC3239FF,0xFFFFFE38);
    emit(0x06000000,0x06000000);pop(4);
    emit(0xE7000000,0);emit(0xFC323864,0xFF73FFFF);
    bone(13,0xEF18);bone(14,0xF058);bone(15,0xF190);pop(3);
    pop(1);emit(0xB8000000,0);
    if(out>map_root)std::abort();
    for(uint32_t p=root;p<out;p+=8){
        const uint32_t w0=MEM_W(0,a(p)),w1=MEM_W(4,a(p));
        // The native map always selects the duplicate fist as its held prop.
        const bool prop=w0==0x06000000 && w1==0x06000000;
        MEM_W(0,a(bare_player_root+p-root))=prop?0:w0;
        MEM_W(4,a(bare_player_root+p-root))=prop?0:w1;
        MEM_W(0,a(map_root+p-root))=prop?0:w0;
        MEM_W(4,a(map_root+p-root))=prop?0:
            (w0==0x06000000 && w1==(bank&0xFFFFFF)+head ? map_head&0xFFFFFF : w1);
    }
    // Adam's normal geometry, with the held weapon omitted for companion roles.
    out=adam_root;
    emit(0xE7000000,0);emit(0xFC323864,0xFF73FFFF);
    emit(0x06000000,(adam_bank&0xFFFFFF)+0x3008);
    auto adam_bone=[&](int j,uint32_t part){emit(0x01040040,0x07000000+(j-1)*64);emit(0x06000000,(adam_bank&0xFFFFFF)+part);};
    adam_bone(1,0xBA0);adam_bone(2,0x830);adam_bone(3,0x540);pop(3);
    adam_bone(4,0x14A0);adam_bone(5,0x1130);adam_bone(6,0xE40);pop(3);
    adam_bone(7,0x2BD8);adam_bone(8,0x1A70);adam_bone(9,0x17E0);pop(2);
    adam_bone(10,0x1F30);adam_bone(11,0x1D30);adam_bone(12,0x1B50);pop(3);
    adam_bone(13,0x24D0);adam_bone(14,0x2310);adam_bone(15,0x2120);pop(3);
    pop(1);emit(0xB8000000,0);
    loaded=true;
    std::fprintf(stderr,"[bh-daisy] Full-body asset loaded from user ROM; retargeted player list ready.\n");
}

void load_adam(uint8_t* rdram){
    if(adam_loaded)return;
    const uint32_t source=MEM_W(0,a(0x8006AA68));
    if(source<0x80000400 || source>0x803D0000)return;
    std::memcpy(rdram+(adam_bank&0xFFFFFF),rdram+(source&0xFFFFFF),0x3400);
    std::set<uint32_t> visited;
    auto walk=[&](auto&& self,uint32_t offset)->void {
        if(!visited.insert(offset).second)return;
        for(uint32_t at=offset;at+8<0x3400;at+=8){
            uint32_t w0=MEM_W(0,a(adam_bank+at)),w1=MEM_W(4,a(adam_bank+at));
            const unsigned op=w0>>24;
            if((op==4||op==6||op==0xFD) && (w1>>24)==1){
                const uint32_t target=w1&0xFFFFFF;
                if(target>=0x3400)std::abort();
                MEM_W(4,a(adam_bank+at))=(adam_bank&0xFFFFFF)+target;
                if(op==6)self(self,target);
            }
            if(op==0xFC){
                // Adam's materials compute in cycle 0 then pass COMBINED in
                // cycle 1. NPCs render in one cycle (which uses cycle 1).
                // Duplicate cycle 0 into cycle 1 in this private model copy.
                uint32_t next0=(w0&~0x1FFu)|(((w0>>20)&15)<<5)|((w0>>15)&31);
                uint32_t next1=(w1&0xF003FE00u)|(((w1>>28)&15)<<24)|(((w0>>12)&7)<<21)|(((w0>>9)&7)<<18)|(((w1>>15)&7)<<6)|(((w1>>12)&7)<<3)|((w1>>9)&7);
                MEM_W(0,a(adam_bank+at))=next0;MEM_W(4,a(adam_bank+at))=next1;
            }
            if(op==0xB8 || (op==6 && (w0&0x10000)))break;
        }
    };
    walk(walk,0x31E0);adam_loaded=true;
}

void load_chair(uint8_t* rdram){
    if(chair_loaded)return;
    // Daisy's baked body list also contains the Alpha One chair. Its first
    // gray section and the final furniture sections are separate draw ranges;
    // retain those, omitting the intervening skin/red character geometry.
    const uint32_t source=MEM_W(0,a(0x8006AA6C));
    uint32_t out=chair_list;
    auto emit=[&](uint32_t x,uint32_t y){MEM_W(0,a(out))=x;MEM_W(4,a(out))=y;out+=8;};
    for(uint32_t start:{chair_list,adam_chair_list}){
        out=start;
        emit(0xE7000000,0);emit(0xFC323864,0xFF73FFFF);
        for(auto [first,last]:{std::pair{0x11DF0,0x11EA8},std::pair{0x12310,0x12750}}){
            for(int p=first;p<last;p+=8){
                // The first 12 gold triangles draw the original shoulder pad.
                // Daisy's HD ship uniform uses cloth straps. The last three
                // triangles share the vertex load and draw her boot buckle.
                if(p>=0x124E8 && p<0x12518)continue;
                if(start==adam_chair_list && p>=0x124E0 && p<0x12528)continue;
                emit(MEM_W(p,a(source)),MEM_W(p+4,a(source)));
            }
        }
    }
    // N64 fixed-point identity plus the seated pelvis translation. Kept
    // outside the animated joint buffer, so animation decoding is untouched.
    for(int i=0;i<64;i+=4)MEM_W(i,a(seat_matrix))=0;
    for(int i:{0,5,10,15})MEM_H(i*2,a(seat_matrix))=1;
    MEM_H(24,a(seat_matrix))=7;MEM_H(26,a(seat_matrix))=144;MEM_H(28,a(seat_matrix))=-84;
    out=seated_root;
    emit(0x06000000,adam_chair_list&0xFFFFFF);
    emit(0x01040040,seat_matrix&0xFFFFFF);
    emit(0x06000000,adam_root&0xFFFFFF);
    emit(0xBD000000,0);emit(0xB8000000,0);
    chair_loaded=true;
}

void apply_health(uint8_t* rdram,bool proportional){
    if(overlay!=1 && overlay!=2)return;
    const auto p=uint32_t(MEM_W(0,a(player_pointer)));
    const int current=MEM_HU(0,a(maximum));
    if(!player_valid(p) || current<1 || current>30000)return;
    if(!base_health)base_health=current;
    const int target=choice?std::max(1,base_health*7/10):base_health;
    if(MEM_BU(0x1A,a(p))==0){
        const int hp=MEM_H(0x1C,a(p));
        const int adjusted=proportional && hp>0 ? std::max(1,hp*target/current) : hp;
        MEM_H(0x1C,a(p))=std::clamp(adjusted,0,target);
    }
    MEM_H(0,a(maximum))=target;last_maximum=target;
}
void choose(uint8_t* rdram,bool value){
    const bool changed=choice!=value;choice=value;apply_health(rdram,changed);
    const int slot=MEM_W(0,a(0x80047F84));
    if(slot>=0 && slot<3)try{
        const auto file=recomp::get_config_path()/("character-slot-"+std::to_string(slot+1)+".txt");
        auto temporary=file;temporary+=".tmp";
        {std::ofstream out(temporary);out<<(choice?"Daisy\n":"Adam\n");out.flush();if(!out)throw std::runtime_error("write failed");}
        std::filesystem::rename(temporary,file);
    }catch(const std::exception& e){std::fprintf(stderr,"[bh-daisy] Could not remember character selection: %s\n",e.what());}
    std::fprintf(stderr,"[bh-daisy] Player=%s speed=%.2f health=%d\n",choice?"Daisy":"Adam",choice?1.15:1.0,last_maximum);
}
void text_line(uint8_t* rdram,const recomp_context* ctx,const std::string& line,int row,int r=210,int g=210,int b=160,int column=0x80){
    auto write=[&](const std::string& s){for(size_t i=0;i<=s.size();++i)MEM_B(i,a(string))=s.c_str()[i];};
    auto c=call_context(ctx);write("%C");c.r4=a(string);c.r5=r;c.r6=g;c.r7=b;drawText(rdram,&c);
    c=call_context(ctx);write("%@"+line);c.r4=a(string);c.r5=column;c.r6=row;drawText(rdram,&c);
}
void selection(uint8_t* rdram,recomp_context* ctx){
    if(!enabled)return;
    const int slot=MEM_W(0,a(0x80047F84));
    if(slot>=0 && slot<3){
        std::ifstream in(recomp::get_config_path()/("character-slot-"+std::to_string(slot+1)+".txt"));
        std::string saved;if(in>>saved)choice=saved=="Daisy";
    }
    // The selector runs for both new and resumed files. No EEPROM bits are
    // repurposed, and the original frontend keeps ownership of save slots.
    if(const char* test=std::getenv("BH_DAISY_CHARACTER")){
        choose(rdram,std::string(test)=="daisy");load_assets(rdram,ctx);return;
    }
    constexpr uint32_t adam_image=0x8079A000,daisy_image=0x8079B600;
    for(size_t i=0;i<adam_portrait.size();++i)MEM_B(i,a(adam_image))=adam_portrait[i];
    auto pc=call_context(ctx);pc.r4=a(daisy_image);pc.r5=0x94E500;pc.r6=0x1600;func_800101F0_10DF0(rdram,&pc);
    // The native background blitter consumes 32x32 tiles; communication
    // portraits are linear 64-pixel rows. Use private tiled menu copies.
    for(uint32_t image:{adam_image,daisy_image}){
        std::array<uint8_t,4096> pixels;
        for(int i=0;i<4096;++i)pixels[i]=MEM_BU(i,a(image));
        for(int y=0;y<64;++y)for(int x=0;x<64;++x)
            MEM_B(((y/32)*2+x/32)*1024+(y%32)*32+x%32,a(image))=pixels[y*64+x];
    }
    menu=true;bool selected=choice, released=false;uint16_t previous=0xFFFF;
    for(;;){
        // Clear the complete framebuffer before the native starfield. Its 4:3
        // texture alone leaves old, widescreen HUD pixels in the side margins.
        auto c=call_context(ctx);c.r4=1;func_800791A0_49650(rdram,&c);
        c=call_context(ctx);c.r4=0x0408A8F0;c.r5=2;c.r6=1;c.r7=8;
        MEM_W(0x10,c.r29)=0;MEM_W(0x14,c.r29)=0;
        MEM_W(0x18,c.r29)=320;MEM_W(0x1C,c.r29)=240;
        MEM_W(0x20,c.r29)=0x3F800000;MEM_W(0x24,c.r29)=0x3F800000;MEM_W(0x28,c.r29)=0x0409E8F0;
        func_80005C5C_685C(rdram,&c);
        c=call_context(ctx);func_80003064_3C64(rdram,&c);
        const uint16_t buttons=MEM_HU(0,a(0x80047588));
        const int x=MEM_B(2,a(0x80047588)),y=MEM_B(3,a(0x80047588));
        if(x<-20 || y>20 || (buttons&0xA00))selected=false;
        if(x>20 || y<-20 || (buttons&0x500))selected=true;
        if(!(buttons&0x9000))released=true;
        // Portraits are opaque UI sprites, independent of the background's
        // coverage/blender mode. Native communication portraits use this mode.
        uint32_t ui=MEM_W(0,a(0x8005BB2C));
        MEM_W(0,a(ui))=0xE7000000;MEM_W(4,a(ui))=0;
        MEM_W(8,a(ui))=0xB900031D;MEM_W(12,a(ui))=0x0F0A4000;
        MEM_W(0,a(0x8005BB2C))=ui+16;
        for(int index=0;index<2;++index){
            const uint32_t image=index?daisy_image:adam_image;
            c=call_context(ctx);c.r4=a(image);c.r5=2;c.r6=1;c.r7=8;
            MEM_W(0x10,c.r29)=index?198:58;MEM_W(0x14,c.r29)=58;
            MEM_W(0x18,c.r29)=64;MEM_W(0x1C,c.r29)=64;
            MEM_W(0x20,c.r29)=0x3F800000;MEM_W(0x24,c.r29)=0x3F800000;MEM_W(0x28,c.r29)=a(image+0x1400);
            func_80005C5C_685C(rdram,&c);
        }
        c=call_context(ctx);func_8000AFDC_BBDC(rdram,&c);
        text_line(rdram,ctx,"SELECT YOUR OPERATIVE",0,130,240,100);
        for(int index=0;index<2;++index){
            const bool active=selected==bool(index);
            const std::string label=index?(active?"< DAISY >":"  DAISY  "):(active?"< ADAM >":"  ADAM  ");
            for(size_t i=0;i<=label.size();++i)MEM_B(i,a(string))=label.c_str()[i];
            c=call_context(ctx);c.r4=a(string);c.r5=0;func_8000A2B8_AEB8(rdram,&c);
            const int left=(index?230:90)-int16_t(c.r2)/2;
            const int advance=std::max(1,int(MEM_BU(0,a(0x800319C1))));
            const int column=(left-30+advance/2)/advance;
            text_line(rdram,ctx,label,6,active?255:120,active?220:120,80,column);
        }
        text_line(rdram,ctx,selected?"SPEED 115   HEALTH 70":"SPEED 100   HEALTH 100",7);
        text_line(rdram,ctx,"A / START TO CONFIRM",9);
        c=call_context(ctx);func_8000B044_BC44(rdram,&c);
        c=call_context(ctx);func_8000505C_5C5C(rdram,&c);
        if(released && (buttons&~previous&0x9000))break;
        previous=buttons;
    }
    menu=false;choose(rdram,selected);load_assets(rdram,ctx);
}
template<void (*Original)(uint8_t*,recomp_context*)>
void start(uint8_t* rdram,recomp_context* ctx){selection(rdram,ctx);Original(rdram,ctx);}
void indoor_collision(uint8_t* rdram,recomp_context* ctx){
    const bool scale=step_active && !step_scaled && uint32_t(ctx->r5)==0x800E7340;
    const auto p=uint32_t(ctx->r5);const int32_t x=scale?MEM_W(0,a(p)):0,z=scale?MEM_W(8,a(p)):0;
    if(scale){put(rdram,p,std::bit_cast<float>(x)*1.15f);put(rdram,p+8,std::bit_cast<float>(z)*1.15f);step_scaled=true;}
    func_8007B65C_16371C(rdram,ctx);

}

uint32_t npc_entry(uint8_t* rdram){
    const unsigned level=MEM_BU(0,a(0x800E6EFE)),index=MEM_BU(0,a(0x800E6EFD));
    return level<5 && index<13?0x8009E4C8+level*0xD0+index*16:0;
}
bool companion(uint8_t* rdram){
    if(overlay!=2)return false;
    const uint32_t entry=npc_entry(rdram);
    return entry && uint32_t(MEM_W(0,a(entry)))==0x05012750 && MEM_W(0,a(0x800E6EDC));
}
void finish_hd(uint8_t*,uint32_t,uint32_t,bool,bool);
void npc_draw(uint8_t* rdram,recomp_context* ctx){
    const uint32_t entry=npc_entry(rdram),pose=0x800E6AD8;
    const uint32_t model=entry?MEM_W(0,a(entry)):0;
    const bool adam=selected();
    const Model companion_model=adam?Model::AdamShip:Model::DaisyShip;
    const bool hd=enabled && (!adam || model==0x05012750) && bh::models::enabled(companion_model);
    if((!adam && !hd) || (model!=0x05012750 && model!=0x0D00F650)){
        func_8007F8F4_1679B4(rdram,ctx);return;
    }
    if(hd && model==0x05012750){
        // This actor has a baked body and only five animated attachments.
        // Keep its native root transform and decode those attachments in situ.
        load_chair(rdram);
        begin_hd(companion_model,pose);
        hd_frame->model_space=true;
        const uint32_t begin=MEM_W(0,a(0x8005BB2C));
        func_8007F8F4_1679B4(rdram,ctx);
        finish_hd(rdram,begin,model,false,true);
        return;
    }
    load_assets(rdram,ctx);
    if(!hd)load_adam(rdram);
    else begin_hd(Model::DaisyShip,pose);
    std::array<uint8_t,0x400> saved;std::memcpy(saved.data(),rdram+(pose&0xFFFFFF),saved.size());
    const uint8_t count=MEM_BU(12,a(entry));
    auto saved_h=[&](int bone,int axis){int16_t v;std::memcpy(&v,saved.data()+((bone*64+axis*2)^2),2);return v;};
    auto saved_f=[&](int bone,int axis){float v;std::memcpy(&v,saved.data()+bone*64+8+axis*4,4);return v;};
    for(int j=1;j<16;++j){
        const int dj=daisy_joint[j];
        for(int axis=0;axis<3;++axis){
            MEM_H(axis*2,a(pose+j*64))=model==0x0D00F650 && dj?saved_h(dj,axis):0;
            const float bind=hd?bh::models::bind(Model::DaisyShip)[j][axis]:MEM_H(axis*2,a(0x8003BAE0+(j-1)*16));
            const float delta=model==0x0D00F650 && dj?saved_f(dj,axis)-MEM_H(axis*2,a(bank+0xF800+(dj-1)*16)):0;
            put(rdram,pose+j*64+8+axis*4,bind+delta);
        }
    }
    if(model==0x05012750){
        // Seated Daisy's moving channels are forearm, hand, head, hair, foot.
        // Her torso/legs are baked into the mesh. Retarget those moving parts
        // onto a full seated rig, with the original chair retained.
        load_chair(rdram);
        put(rdram,pose+8,0);put(rdram,pose+12,0);put(rdram,pose+16,0);
        for(int axis=0;axis<3;++axis)MEM_H(axis*2,a(pose))=0;
        for(int leg:{1,4})MEM_H(0,a(pose+leg*64))=-2048;
        for(int leg:{2,5})MEM_H(0,a(pose+leg*64))=2048;
        MEM_H(0,a(pose+11*64))=-2048;MEM_H(0,a(pose+14*64))=-2048;
        for(int axis=0;axis<3;++axis){
            MEM_H(axis*2,a(pose+9*64))=saved_h(3,axis);
            MEM_H(axis*2,a(pose+11*64))+=saved_h(1,axis);
            MEM_H(axis*2,a(pose+12*64))=saved_h(2,axis);
            MEM_H(axis*2,a(pose+6*64))+=saved_h(5,axis);
        }
    }
    const uint32_t replacement=(model==0x05012750?seated_root:adam_root)&0xFFFFFF;
    MEM_W(0,a(entry))=replacement;MEM_B(12,a(entry))=16;
    const uint32_t begin=MEM_W(0,a(0x8005BB2C));
    func_8007F8F4_1679B4(rdram,ctx);
    if(hd)finish_hd(rdram,begin,replacement,false,model==0x05012750);
    MEM_W(0,a(entry))=model;MEM_B(12,a(entry))=count;
    std::memcpy(rdram+(pose&0xFFFFFF),saved.data(),saved.size());
}

void retarget_player_pose(uint8_t* rdram,uint32_t pose){
    for(int j=1;j<16;++j){
        const int dj=daisy_joint[j];
        for(int axis=0;axis<3;++axis){
            const float old_bind=MEM_H(axis*2,a(0x8003BAE0+(j-1)*16));
            const float new_bind=hd_frame ? bh::models::bind(hd_frame->model)[j][axis] : (ship_art && j==9 ? art::head_bind[axis] :
                dj?MEM_H(axis*2,a(bank+0xF800+(dj-1)*16)):old_bind);
            const uint32_t at=pose+j*64+8+axis*4;
            // The fallback hand cannot follow wrist translation independently.
            // Keep the prop's pivot in its rigid palm while retaining wrist rotation.
            put(rdram,at,!hd_frame && j==12?rom_palm[axis]:get(rdram,at)+new_bind-old_bind);
        }
    }
}
// The native prop table uses Adam's closed fist in its empty slots. Skip
// only this actor's duplicate fist, leaving its segment setup intact.
bool native_prop_is_fist(uint8_t* rdram,uint32_t begin,uint32_t actor){
    const uint32_t bank_base=MEM_W(0,a(0x80031C84))&0xFFFFFF;
    for(uint32_t p=actor;p>begin;){
        p-=8;
        if(uint32_t(MEM_W(0,a(p)))==weapon_segment)
            return (uint32_t(MEM_W(4,a(p)))&0xFFFFFF)==bank_base+native_fist_offset;
    }
    return false;
}
void replace_player_list(uint8_t* rdram,uint32_t begin,uint32_t replacement=root){
    const uint32_t end=MEM_W(0,a(0x8005BB2C));
    if(end>=begin && end-begin<0x10000)for(uint32_t p=begin;p<end;p+=8){
        if(uint32_t(MEM_W(0,a(p)))==0x06000000 && uint32_t(MEM_W(4,a(p)))==0x010031E0){
            const bool unarmed=replacement==root && native_prop_is_fist(rdram,begin,p);
            MEM_W(4,a(p))=(unarmed?bare_player_root:replacement)&0xFFFFFF;
        }
    }
}
void finish_hd(uint8_t* rdram,uint32_t begin,uint32_t expected,bool weapon,bool chair=false){
    if(!hd_frame)return;
    const uint32_t end=MEM_W(0,a(0x8005BB2C));
    if(hd_captured && end>=begin && end-begin<0x10000)for(uint32_t p=begin;p<end;p+=8){
        if(uint32_t(MEM_W(0,a(p)))!=0x06000000 || uint32_t(MEM_W(4,a(p)))!=expected)continue;
        std::vector<std::pair<uint32_t,uint32_t>> cmds;
        if(chair)cmds.emplace_back(0x06000000,(hd_frame->model==Model::AdamShip?adam_chair_list:chair_list)&0xFFFFFF);
        cmds.emplace_back(bh::models::opcode,bh::models::publish(hd_frame));
        if(weapon && !native_prop_is_fist(rdram,begin,p)){
            for(int j:{7,10,11,12})cmds.emplace_back(0x01040040,0x07000000+(j-1)*64);
            cmds.emplace_back(0x01040040,0x070003C0);
            cmds.emplace_back(0xE7000000,0);cmds.emplace_back(0xBB000000,0x80008000);
            cmds.emplace_back(0xFC3239FF,0xFFFFFE38);
            cmds.emplace_back(0x06000000,0x06000000);
            for(int j=0;j<5;++j)cmds.emplace_back(0xBD000000,0);
        }
        const uint32_t extra=(cmds.size()-1)*8;
        std::memmove(rdram+((p+8+extra)&0xFFFFFF),rdram+((p+8)&0xFFFFFF),end-p-8);
        for(auto [w0,w1]:cmds){MEM_W(0,a(p))=w0;MEM_W(4,a(p))=w1;p+=8;}
        MEM_W(0,a(0x8005BB2C))=end+extra;break;
    }
    hd_frame.reset();hd_pose=0;
}
void map_pose(uint8_t* rdram,recomp_context* ctx){
    if(hd_frame && uint32_t(ctx->r4)==hd_pose){
        // The map initializes a fresh native pose inside its draw function,
        // so retarget after that decode, immediately before matrix building.
        if(drawing_map && hd_frame->model==Model::DaisyField)retarget_player_pose(rdram,hd_pose);
        const uint32_t matrices=MEM_W(0,a(0x8005BB38));
        func_8000CC3C_D83C(rdram,ctx);
        auto read_matrix=[&](unsigned joint){
            bh::models::Matrix result;
            const uint32_t address=matrices+(joint-1)*64;
            for(int k=0;k<16;++k)
                result[k]=float(MEM_H(k*2,a(address)))+float(MEM_HU(32+k*2,a(address)))/65536.f;
            return result;
        };
        if(hd_frame->model_space){
            // Forearm and hand are nested in the original display list;
            // head and boot each have an independent chair-space matrix.
            using bh::models::multiply;
            auto& fitted=hd_frame->local;
            const bool adam=hd_frame->model==Model::AdamShip;
            fitted=adam?alpha_one::adam_seated:alpha_one::seated;
            auto attachment=[&](unsigned j){
                auto m=read_matrix(j);
                if(adam)for(int k=0;k<3;++k)m[12+k]+=alpha_one::adam_attachment_delta[j-1][k];
                if(!adam && j==3)m[13]+=alpha_one::seated_head_offset_y;
                return m;
            };
            const auto forearm=attachment(1);
            fitted[11]=multiply(fitted[11],forearm);
            fitted[12]=multiply(fitted[12],multiply(attachment(2),forearm));
            fitted[9]=multiply(fitted[9],attachment(3));
            fitted[6]=multiply(fitted[6],attachment(5));
        }else{
            for(int j=1;j<16;++j)hd_frame->local[j]=read_matrix(j);
        }
        hd_captured=true;return;
    }
    if(!drawing_map || !selected() || uint32_t(ctx->r4)!=0x80157600){func_8000CC3C_D83C(rdram,ctx);return;}
    std::array<uint8_t,0x400> saved;std::memcpy(saved.data(),rdram+0x157600,saved.size());
    retarget_player_pose(rdram,0x80157600);func_8000CC3C_D83C(rdram,ctx);
    std::memcpy(rdram+0x157600,saved.data(),saved.size());
}
void map_draw(uint8_t* rdram,recomp_context* ctx){
    const Model model=player_model_variant();
    const bool hd=player_hd_enabled(rdram,model);
    if(!selected() && !hd){func_80097994_A6944(rdram,ctx);return;}
    if(selected())load_assets(rdram,ctx);
    const uint32_t begin=MEM_W(0,a(0x8005BB2C));
    if(hd)begin_hd(model,0x80157600);
    // Only Daisy changes the native translations during matrix construction.
    std::array<uint8_t,0x400> saved;
    const bool save_pose=hd && model==Model::DaisyField;
    if(save_pose)std::memcpy(saved.data(),rdram+0x157600,saved.size());
    drawing_map=true;func_80097994_A6944(rdram,ctx);drawing_map=false;
    if(hd)finish_hd(rdram,begin,0x010031E0,false);
    else replace_player_list(rdram,begin,map_root);
    if(save_pose)std::memcpy(rdram+0x157600,saved.data(),saved.size());
}

void portrait_load(uint8_t* rdram,recomp_context* ctx){
    const int slot=int16_t(ctx->r4);func_80017BF8_187F8(rdram,ctx);
    if(selected() && portrait_ready && (slot==0 || slot==3))
        for(size_t i=0;i<adam_portrait.size();++i)MEM_B(i,a(0x80265A80))=adam_portrait[i];
}
void portrait_draw(uint8_t* rdram,recomp_context* ctx){
    const bool adam=selected() && portrait_ready && (uint16_t(ctx->r6)==0 || uint16_t(ctx->r6)==0x35);
    // Helmet visor has no eye animation. Neutral mouth until a matching atlas
    // is authored; never overlay Daisy's facial features on Adam's portrait.
    const auto mouth=MEM_W(0x10,ctx->r29);
    if(adam){ctx->r7=0;MEM_W(0x10,ctx->r29)=0;}
    func_800190D4_19CD4(rdram,ctx);
    if(adam)MEM_W(0x10,ctx->r29)=mouth;
}
void play_dialogue(uint8_t* rdram,recomp_context* ctx){
    const unsigned id=uint16_t(ctx->r4);
    dialogue_text.clear();dialogue_index=-1;
    func_80018D7C_1997C(rdram,ctx);
    if(!selected())return;
    const int index=MEM_H(0,a(0x8006C558));
    if(index<0 || index>255 || MEM_W(0,a(0x8003447C)) || MEM_W(0,a(0x80034484)))return;
    const uint32_t offsets=MEM_W(0,a(0x8006C550)),base=MEM_W(0,a(0x80034460));
    if(offsets<0x80000400 || offsets>0x803FF800 || base<0x80000400 || base>0x803F0000)return;
    const unsigned first=MEM_HU(index*2,a(offsets)),last=MEM_HU((index+1)*2,a(offsets));
    if(last<=first || last-first>3000)return;
    std::string original;for(unsigned p=first;p<last;++p)original+=char(MEM_BU(p,a(base)));
    // Each operative can have independent cases. This first case prepends a
    // two new pages; every original page and its control markers remain intact.
    if(companion_call){
        dialogue_text="I'll keep the Alpha One;safe while you explore;the world on foot.@Be careful out there.;You can move faster;but have less protection.@"+original;
        dialogue_index=index;
        std::fprintf(stderr,"[bh-daisy] Adam Alpha One dialogue case: level=%d native_id=%u index=%d\n",MEM_W(0,a(0x80047F90)),id,index);
    }
}
void dialogue_draw(uint8_t* rdram,recomp_context* ctx){
    if(!selected() || dialogue_text.empty() || MEM_H(0,a(0x8006C558))!=dialogue_index || MEM_W(0,a(0x8003447C))){
        func_80017490_18090(rdram,ctx);return;
    }
    constexpr uint32_t text=0x80798000,table=0x80799000;
    if(dialogue_text.size()>=0x1000){func_80017490_18090(rdram,ctx);return;}
    for(size_t i=0;i<dialogue_text.size();++i)MEM_B(i,a(text))=dialogue_text[i];
    const int32_t offsets=MEM_W(0,a(0x8006C550));
    MEM_H(dialogue_index*2,a(table))=0;MEM_H((dialogue_index+1)*2,a(table))=dialogue_text.size();
    MEM_W(0,a(0x8006C550))=table;ctx->r4=a(text);
    func_80017490_18090(rdram,ctx);MEM_W(0,a(0x8006C550))=offsets;
}
// The console's native conversation window, choice input and highlighting are
// reused here. Private text/tables are scoped to the draw; no mission-key choice
// is ever confirmed by the native script engine.
void conversation_choices(uint8_t* rdram,recomp_context* ctx){
    if(!switch_prompt){func_8001A160_1AD60(rdram,ctx);return;}
    constexpr uint32_t labels=0x80038540;
    std::array<uint8_t,0xA0> saved;
    for(size_t i=0;i<saved.size();++i)saved[i]=MEM_BU(i,a(labels));
    auto label=[&](uint32_t at,const char* value){
        do{MEM_B(0,a(at++))=*value;}while(*value++);
    };
    // The right label is longer than "No". It temporarily occupies unused
    // translated strings in the same block; restore every byte after drawing.
    label(0x80038540,"   Talk    ");label(0x80038554,"%CSwap Character\n");
    label(0x80038590,"   %CTalk    ");label(0x800385A4,"Swap Character\n");
    const int language=MEM_W(0,a(0x800313D0));MEM_W(0,a(0x800313D0))=0;
    func_8001A160_1AD60(rdram,ctx);
    MEM_W(0,a(0x800313D0))=language;
    for(size_t i=0;i<saved.size();++i)MEM_B(i,a(labels))=saved[i];
    const uint16_t buttons=MEM_HU(0,a(0x80047588));
    if(!(buttons&0xC000))prompt_released=true;
    if(prompt_released && !prompt_action){
        if((buttons&~prompt_previous)&0x4000)prompt_action=3;
        else if(MEM_W(0,a(0x80034498)))prompt_action=MEM_W(0,a(0x80034490))?1:2;
    }
    prompt_previous=buttons;
    // Consuming this ourselves prevents the native Yes/No handler from
    // setting/clearing a mission flag on its following frame.
    MEM_W(0,a(0x80034498))=0;
}
void conversation_update(uint8_t* rdram,recomp_context* ctx){
    if(!switch_prompt){func_80017CA4_188A4(rdram,ctx);return;}
    constexpr uint32_t text=0x80799400,table=0x80799500,portraits=0x80799510;
    constexpr char message[]="What would you like to do?";
    for(size_t i=0;i<sizeof(message);++i)MEM_B(i,a(text))=message[i];
    MEM_H(0,a(table))=0;MEM_H(2,a(table))=sizeof(message);MEM_B(0,a(portraits))=0xFF;
    const int32_t old_text=MEM_W(0,a(0x80034460)),old_table=MEM_W(0,a(0x8006C550)),old_portraits=MEM_W(0,a(0x80034468));
    MEM_W(0,a(0x80034460))=text;MEM_W(0,a(0x8006C550))=table;MEM_W(0,a(0x80034468))=portraits;
    func_80017CA4_188A4(rdram,ctx);
    MEM_W(0,a(0x80034460))=old_text;MEM_W(0,a(0x8006C550))=old_table;MEM_W(0,a(0x80034468))=old_portraits;
    if(prompt_action){
        MEM_W(0,a(0x80034494))=0;MEM_H(0,a(0x8006C564))=-1;
    }
}
void talk(uint8_t* rdram,recomp_context* ctx){
    const unsigned object=MEM_W(0,a(0x800E662C));
    const bool eligible=companion(rdram) && object<16 && MEM_BU(0,a(0x800E66A8+object*48))==31 && !(MEM_W(0,a(0x800E65A8))&0x10000);
    if(eligible && !switch_prompt && MEM_HU(0,a(0x8006C55E))==0xFFFF && !MEM_W(0,a(0x8003449C))){
        switch_prompt=true;prompt_action=0;prompt_object=object;prompt_released=false;prompt_previous=0xFFFF;
        prompt_flags=MEM_W(0,a(0x800E65A8));prompt_mode=MEM_W(0,a(0x80052ADC));
        dialogue_text.clear();
        auto c=call_context(ctx);c.r4=0;func_80017B08_18708(rdram,&c);
        MEM_W(0,a(0x80034494))=1;MEM_W(0,a(0x80034490))=1;MEM_W(0,a(0x80034498))=0;
        MEM_W(0,a(0x800E65A8))=prompt_flags|2;
        std::fprintf(stderr,"[bh-daisy] Native Talk / Swap Character choice opened.\n");return;
    }
    if(!switch_prompt){companion_call=eligible;func_8007B124_1631E4(rdram,ctx);companion_call=false;}
}
}
bool selected(){return enabled && choice;}
bool modal_open(){return menu || switch_prompt;}
float movement_scale(){return selected()?1.15f:1.0f;}
void request_test(int command){if(std::getenv("BH_DEBUG_COMMANDS"))test_request=command;}
void state_restored(uint8_t* rdram,unsigned character){
    if(character==1 || character==2)choice=character==2;
    dialogue_text.clear();switch_prompt=false;
    apply_health(rdram,false);
}
void frame(uint8_t* rdram,recomp_context* ctx){
    if(!enabled || menu)return;
    if(overlay==1 || overlay==2){
        if(!loaded)load_assets(rdram,ctx);
        apply_health(rdram,false);
    }
    if(overlay==2){
        const int now=MEM_W(0,a(0x80052548));
        if(now!=room){room=now;switch_prompt=false;}
    }
    const int test=test_request.exchange(0);
    if((test==1 || test==2) && (overlay==1 || overlay==2))choose(rdram,test==2);
    if(test==3 && companion(rdram)){
        for(int i=0;i<MEM_W(0,a(0x800E668C)) && i<16;++i)if(MEM_BU(0,a(0x800E66A8+i*48))==31){
            MEM_W(0,a(0x800E662C))=i;auto c=call_context(ctx);c.r4=i;talk(rdram,&c);break;
        }
    }
    if(switch_prompt && prompt_action && MEM_HU(0,a(0x8006C558))==0xFFFF && !MEM_W(0,a(0x8003449C))){
        switch_prompt=false;MEM_W(0,a(0x800E65A8))=prompt_flags;MEM_W(0,a(0x80052ADC))=prompt_mode;
        const int action=prompt_action;prompt_action=0;
        if(action==2)choose(rdram,!choice);
        else if(action==1 && companion(rdram)){
            MEM_W(0,a(0x800E662C))=prompt_object;
            auto c=call_context(ctx);c.r4=prompt_object;
            companion_call=true;func_8007B124_1631E4(rdram,&c);companion_call=false;
        }
    }
}
void indoor_movement(uint8_t* rdram,recomp_context* ctx){
    step_active=selected() && MEM_W(0,a(0x800E65A8))==1 && uint32_t(ctx->r4)==0x800E6A78;
    step_scaled=false;func_8007CAA8_164B68(rdram,ctx);step_active=false;
}
void player_draw(uint8_t* rdram,recomp_context* ctx,bool indoor){
    auto original=indoor?func_8007EFD4_167094:func_800EF14C_FE0FC;
    const Model model=player_model_variant();
    const bool hd=player_hd_enabled(rdram,model);
    if(!selected() && !hd){original(rdram,ctx);return;}
    const uint32_t pose=indoor?0x800E6F00:0x80157600;
    if(hd)begin_hd(model,pose);
    std::array<uint8_t,0x400> saved;
    if(model==Model::DaisyField){
        load_assets(rdram,ctx);
        std::memcpy(saved.data(),rdram+(pose&0xFFFFFF),saved.size());
        retarget_player_pose(rdram,pose);
        put(rdram,pose+12,get(rdram,pose+12)-9.0f);
    }
    const uint32_t begin=MEM_W(0,a(0x8005BB2C));original(rdram,ctx);
    if(hd)finish_hd(rdram,begin,0x010031E0,true);else replace_player_list(rdram,begin);
    if(model==Model::DaisyField)std::memcpy(rdram+(pose&0xFFFFFF),saved.data(),saved.size());
}
void vehicle_draw(uint8_t* rdram,recomp_context* ctx){
    const Model variant=player_model_variant();
    const bool hd=player_hd_enabled(rdram,variant);
    const bool driver=ctx->r4==1 && (selected()?!std::getenv("BH_NO_DAISY_DRIVER"):hd);
    const uint32_t begin=MEM_W(0,a(0x8005BB2C));
    func_8010065C_10F60C(rdram,ctx);
    if(!driver)return;
    const uint32_t end=MEM_W(0,a(0x8005BB2C));
    if(end<begin || end-begin>0x10000)return;
    // Vehicles use two baked Adam bodies, bypassing the on-foot renderer.
    // Replace only their emitted calls in the controlled-vehicle pass, keeping
    // the game's seat, steering, visibility, and vehicle transforms intact.
    for(uint32_t at=begin;at<end;at+=8){
        if(uint32_t(MEM_W(0,a(at)))!=0x06000000)continue;
        const uint32_t model=MEM_W(4,a(at));
        if(model!=0x050445A0 && model!=0x09043D50)continue;
        if(!hd)load_assets(rdram,ctx);
        constexpr uint32_t pose=0x807B0100;
        const bool bike=model==0x09043D50;
        const float scale=bike?1.3f:1.f, height=bike?140.f:0.f;
        if(hd)begin_hd(variant,pose,{0,height,0});
        for(int j=0;j<16;++j){
            for(int k=0;k<64;k+=4)MEM_W(k,a(pose+j*64))=0;
            if(!j)continue;
            const int dj=daisy_joint[j];
            for(int axis=0;axis<3;++axis){
                const float bind=hd?bh::models::bind(variant)[j][axis] :
                    (ship_art && j==9?art::head_bind[axis]:
                     dj?MEM_H(axis*2,a(bank+0xF800+(dj-1)*16)):
                        MEM_H(axis*2,a(0x8003BAE0+(j-1)*16)));
                put(rdram,pose+j*64+8+axis*4,bind);
            }
        }
        for(int j:{1,4})MEM_H(0,a(pose+j*64))=bike?-1365:-1024;
        for(int j:{2,5})MEM_H(0,a(pose+j*64))=bike?2048:256;
        for(int j:{3,6})MEM_H(0,a(pose+j*64))=bike?-683:768;
        for(int j:{10,13})MEM_H(0,a(pose+j*64))=-512;
        for(int j:{11,14})MEM_H(0,a(pose+j*64))=-1536;
        const uint32_t matrices=MEM_W(0,a(0x8005BB38));
        auto c=call_context(ctx);c.r4=a(pose);c.r5=16;
        map_pose(rdram,&c);
        std::vector<std::pair<uint32_t,uint32_t>> commands;
        if(hd){
            for(int axis=0;axis<3;++axis)hd_frame->local[0][axis*5]=scale;
            commands.emplace_back(bh::models::opcode,bh::models::publish(hd_frame));
            hd_frame.reset();hd_pose=0;
            MEM_W(0,a(0x8005BB38))=matrices;
        }else{
            // An extra root matrix fits the motorcycle's larger, raised body.
            const uint32_t transform=MEM_W(0,a(0x8005BB38));
            for(int k=0;k<64;k+=4)MEM_W(k,a(transform))=0;
            for(int axis=0;axis<3;++axis){
                const int fixed=int(scale*65536.f);
                MEM_H(axis*10,a(transform))=fixed>>16;
                MEM_H(32+axis*10,a(transform))=fixed&0xFFFF;
            }
            MEM_H(30,a(transform))=1;MEM_H(26,a(transform))=int(height);
            MEM_W(0,a(0x8005BB38))=transform+64;
            commands.emplace_back(0x01040040,transform&0xFFFFFF);
            bool omit_weapon=false;
            for(uint32_t p=root;p<map_root;p+=8){
                uint32_t w0=MEM_W(0,a(p)),w1=MEM_W(4,a(p));
                if(w0==0xB8000000)break;
                if(w0==0x01040040 && w1==0x070003C0)omit_weapon=true;
                if(omit_weapon){if(w0==0xBD000000)omit_weapon=false;continue;}
                if(w0==0x01040040)w1=(matrices+(w1&0xFFFFFF))&0xFFFFFF;
                commands.emplace_back(w0,w1);
            }
            commands.emplace_back(0xBD000000,0);
        }
        const uint32_t extra=(commands.size()-1)*8;
        std::memmove(rdram+((at+8+extra)&0xFFFFFF),rdram+((at+8)&0xFFFFFF),end-at-8);
        for(auto [w0,w1]:commands){MEM_W(0,a(at))=w0;MEM_W(4,a(at))=w1;at+=8;}
        MEM_W(0,a(0x8005BB2C))=end+extra;
        break; // The native pass draws exactly one controlled driver.
    }
}

void overlay_loaded(size_t id){
    if(id<3){overlay=id;room=-1;switch_prompt=false;dialogue_text.clear();}
    if(id==1)recomp::overlays::add_loaded_function(int32_t(0x80097994),map_draw);
    if(!enabled)return;
    if(id==1) voice::outdoor_loaded();
    if(id==0){
        recomp::overlays::add_loaded_function(int32_t(0x800788E4),start<func_800788E4_48D94>);
        recomp::overlays::add_loaded_function(int32_t(0x80078968),start<func_80078968_48E18>);
    }
    if(id==2){
        recomp::overlays::add_loaded_function(int32_t(0x8007B65C),indoor_collision);
        recomp::overlays::add_loaded_function(int32_t(0x8007F8F4),npc_draw);
        recomp::overlays::add_loaded_function(int32_t(0x8007B124),talk);
    }
}
void install(){
    bh::models::install();
    recomp::overlays::add_loaded_function(int32_t(0x8000CC3C),map_pose);
    enabled=std::getenv("BH_NO_DAISY")==nullptr;if(!enabled)return;
    voice::install();
    std::ifstream portrait("assets/daisy/adam-portrait.ci8",std::ios::binary);
    portrait_ready=bool(portrait.read(reinterpret_cast<char*>(adam_portrait.data()),adam_portrait.size()));
    if(!portrait_ready)std::fprintf(stderr,"[bh-daisy] Adam portrait missing: assets/daisy/adam-portrait.ci8\n");
    recomp::overlays::add_loaded_function(int32_t(0x80017BF8),portrait_load);
    recomp::overlays::add_loaded_function(int32_t(0x800190D4),portrait_draw);
    recomp::overlays::add_loaded_function(int32_t(0x80018D7C),play_dialogue);
    recomp::overlays::add_loaded_function(int32_t(0x80017490),dialogue_draw);
    recomp::overlays::add_loaded_function(int32_t(0x80017CA4),conversation_update);
    recomp::overlays::add_loaded_function(int32_t(0x8001A160),conversation_choices);
}
}
