// Character-specific starting weapons, using the native unlimited Pistol slot.
// Keep inventory IDs/save data stable; customize only the controlled actor's
// synchronous input, targeting and hitscan shot, then restore shared tables.
#include "bh/starting_weapons.h"
#include "bh/daisy.h"
#include <array>
#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <librecomp/overlays.hpp>

extern "C" {
void func_800EC484_FB434(uint8_t*, recomp_context*);
void func_800EB534_FA4E4(uint8_t*, recomp_context*);
void func_800FB504_10A4B4(uint8_t*, recomp_context*);
void func_80129354_138304(uint8_t*, recomp_context*);
void func_80129864_138814(uint8_t*, recomp_context*);
void drawText(uint8_t*, recomp_context*);
void func_8001A650_1B250(uint8_t*, recomp_context*);
void func_8001A7A0_1B3A0(uint8_t*, recomp_context*);
}

namespace bh::starting_weapons {
namespace {
constexpr uint32_t kPlayer=0x80052B34, kTypes=0x80257A00;
constexpr uint32_t kWeapons=0x80145BE0, kAnimations=0x8013E45C;
constexpr uint32_t kAnimationRowSize=0x20;
constexpr uint32_t kPistol=kAnimations+kAnimationRowSize;
constexpr uint32_t kWinchester=kAnimations+3*kAnimationRowSize;
constexpr uint32_t kMachineGun=kAnimations+4*kAnimationRowSize;
// Reserve 64 bytes well below the cheats' stack; not part of native saves.
constexpr uint32_t kNames=0x807B0000;
std::atomic_bool option{true};
size_t overlay=0;
gpr addr(uint32_t p) { return int32_t(p); }
bool enabled() {
    static const bool off=[] {
        const char* value=std::getenv("BH_NO_NEW_STARTING_WEAPONS");
        return value && *value && *value!='0';
    }();
    return option.load() && !off;
}
bool controlled(uint8_t* rdram, gpr player) {
    const uint32_t p=uint32_t(player);
    return overlay==1 && p>=0x8004DCD0 && p<0x80050AD0 &&
        (p-0x8004DCD0)%0x5C==0 && player==MEM_W(0,addr(kPlayer));
}
bool pistol_selected(uint8_t* rdram) {
    const int slot=MEM_H(0,addr(0x8004794A));
    return slot>=0 && slot<7 && MEM_BU(slot,addr(0x80048138))==2;
}

template<size_t N> struct SavedWords {
    uint8_t* rdram;
    gpr address;
    std::array<int32_t,N> words;
    SavedWords(uint8_t* ram,uint32_t p):rdram(ram),address(addr(p)) {
        for(size_t i=0;i<N;++i) words[i]=MEM_W(i*4,address);
    }
    ~SavedWords() { for(size_t i=0;i<N;++i) MEM_W(i*4,address)=words[i]; }
};

template<class Call> void with_weapon(uint8_t* rdram,gpr player,Call call) {
    if(!enabled() || !controlled(rdram,player) || !pistol_selected(rdram)) { call();return; }
    const bool rifle=daisy::selected();
    const int attack=rifle?15:13;
    const gpr type=addr(kTypes+MEM_BU(0x1A,player)*0x70), weapon=addr(kWeapons+attack*24);
    const int16_t previous=MEM_H(0x1E,type);
    SavedWords<6> saved(rdram,uint32_t(weapon));
    MEM_H(0,weapon)=rifle?3600:1800;
    MEM_H(2,weapon)=rifle?180:20;
    MEM_H(4,weapon)=rifle?150:0;
    MEM_B(0x14,weapon)=rifle?14:5;
    MEM_H(0x1E,type)=attack;
    MEM_H(4,addr(0x80048140))=int16_t(0x8000);
    call();
    // A native weapon change inside input may have selected another attack.
    if(MEM_H(0x1E,type)==attack) MEM_H(0x1E,type)=previous;
}

void fire(uint8_t* rdram,recomp_context* ctx) {
    if(ctx->r5!=0) { func_80129354_138304(rdram,ctx);return; }
    with_weapon(rdram,ctx->r4,[&]{func_80129354_138304(rdram,ctx);});
}
void shot(uint8_t* rdram,recomp_context* ctx) {
    if(ctx->r5!=0) { func_80129864_138814(rdram,ctx);return; }
    const gpr player=ctx->r4;
    with_weapon(rdram,player,[&]{
        if(std::getenv("BH_STARTING_WEAPONS_TRACE") && enabled() &&
           controlled(rdram,player) && pistol_selected(rdram) &&
           MEM_H(0x1E,player)==0 && MEM_W(0,addr(0x801591A8))==0) {
            const int attack=MEM_H(0x1E,addr(kTypes+MEM_BU(0x1A,player)*0x70));
            const gpr w=addr(kWeapons+attack*24);
            std::fprintf(stderr,"[bh-starting-weapons] %s attack=%d damage=%d range=%d blast=%d delay=%d sound=%d ammo=%d\n",
                daisy::selected()?"Laser Rifle":"Laser Pistol",attack,MEM_H(2,w),MEM_H(0,w),
                MEM_H(4,w),MEM_BU(0x14,w),MEM_H(0xC,w),MEM_H(4,addr(0x80048140)));
        }
        func_80129864_138814(rdram,ctx);
    });
}
gpr name(uint8_t* rdram) {
    const bool rifle=daisy::selected();
    const gpr p=addr(kNames+(rifle?32:0));
    const char* text=rifle?"Laser Rifle":"Laser Pistol";
    for(size_t i=0;;++i) { MEM_B(i,p)=text[i];if(!text[i]) break; }
    return p;
}
void inventory_text(uint8_t* rdram,recomp_context* ctx) {
    // The inventory's centered caption is formatted separately from HUD
    // notifications, in the frontend overlay. Preserve its native centering.
    if(enabled() && overlay==0 && uint32_t(ctx->r4)==0x800ADB74) {
        const int slot=MEM_H(0,addr(0x800D74AE));
        if(slot>=0 && slot<7 && MEM_BU(slot,addr(0x80048138))==2)
            ctx->r7=name(rdram);
    }
    drawText(rdram,ctx);
}
bool rename(recomp_context* ctx) { return enabled() && (overlay==1 || overlay==2) && ctx->r4==25; }
void notification(uint8_t* rdram,recomp_context* ctx) {
    if(!rename(ctx)) { func_8001A650_1B250(rdram,ctx);return; }
    SavedWords<1> saved(rdram,0x800344B4+25*8);
    MEM_W(0,addr(0x800344B4+25*8))=name(rdram);
    func_8001A650_1B250(rdram,ctx);
}
void lookup_name(uint8_t* rdram,recomp_context* ctx) {
    if(rename(ctx)) ctx->r2=name(rdram);
    else func_8001A7A0_1B3A0(rdram,ctx);
}
void update_pose(uint8_t* rdram,recomp_context* ctx,bool rifle) {
    if(MEM_W(0,addr(0x801575DC))!=1) return;
    const int animation=MEM_W(0,addr(0x80157A0C));
    // An older snapshot can contain the Winchester pose used by the previous
    // Laser Rifle. Map the native aim, fire or draw phase in either direction.
    for (int offset : {0, 4, 8}) {
        const int pistol=MEM_W(offset,addr(kPistol));
        const int machine=MEM_W(offset,addr(kMachineGun));
        const int desired=rifle?machine:pistol;
        if (animation==desired) return;
        if (animation!=pistol && animation!=machine && animation!=MEM_W(offset,addr(kWinchester))) continue;
        recomp_context call=*ctx;
        call.r4=addr(0x80157600);call.r5=desired;
        call.r6=0;call.r7=0;func_800EB534_FA4E4(rdram,&call);
        return;
    }
}
}

void set_enabled(bool value) { option=value; }
void player_update(uint8_t* rdram,recomp_context* ctx) {
    const gpr player=ctx->r4;
    if(!controlled(rdram,player) || MEM_BU(0x1A,player)!=0) { func_800EC484_FB434(rdram,ctx);return; }
    const bool rifle=enabled() && daisy::selected();
    update_pose(rdram,ctx,rifle);
    if(!rifle) {
        with_weapon(rdram,player,[&]{func_800EC484_FB434(rdram,ctx);});return;
    }
    // The machine gun's first five words select the two-handed clips and the
    // corresponding native fire keyframe. Keep the starter's original model
    // pointer and Winchester muzzle offsets used by the Laser Rifle.
    SavedWords<8> saved(rdram,kPistol);
    for (int offset=0;offset<0x14;offset+=4)
        MEM_W(offset,addr(kPistol))=MEM_W(offset,addr(kMachineGun));
    for (int offset : {0x18,0x1C})
        MEM_W(offset,addr(kPistol))=MEM_W(offset,addr(kWinchester));
    with_weapon(rdram,player,[&]{func_800EC484_FB434(rdram,ctx);});
}
void targeting_update(uint8_t* rdram,recomp_context* ctx) {
    with_weapon(rdram,MEM_W(0,addr(kPlayer)),[&]{func_800FB504_10A4B4(rdram,ctx);});
}
void install() {
    recomp::overlays::add_loaded_function(int32_t(0x8000A4A4),inventory_text);
    recomp::overlays::add_loaded_function(int32_t(0x8001A650),notification);
    recomp::overlays::add_loaded_function(int32_t(0x8001A7A0),lookup_name);
}
void overlay_loaded(size_t id) {
    if(id<3) overlay=id;
    if(id!=1) return;
    recomp::overlays::add_loaded_function(int32_t(0x80129354),fire);
    recomp::overlays::add_loaded_function(int32_t(0x80129864),shot);
}
}
