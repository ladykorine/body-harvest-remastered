// Optional sandbox tools. Requests cross to the game thread before touching RAM.
#include "bh/cheats.h"
#include "bh/modern_controls.h"
#include "bh/action_controls.h"
#include "bh/savestates.h"
#include "bh/testdrive.h"
#include "bh/daisy.h"
#include <SDL.h>
#include <fstream>
#include <sstream>
#include <array>
#include <algorithm>
#include <atomic>
#include <bit>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <mutex>
#include <string>
#include <vector>
#include "recomp.h"
#include <librecomp/overlays.hpp>
#if BH_WITH_FRONTEND
#include <recompui/config.h>
#include <elements/ui_button.h>
#include <elements/ui_label.h>
#include <elements/ui_select.h>
#include <elements/ui_toggle.h>
#endif

extern "C" {
void func_80071F28_80ED8(uint8_t*,recomp_context*);
void func_80006DDC_79DC(uint8_t*,recomp_context*);
void func_80006DAC_79AC(uint8_t*,recomp_context*);
void func_80007570_8170(uint8_t*,recomp_context*);
void func_800EFEB4_FEE64(uint8_t*,recomp_context*);
void func_80123E90_132E40(uint8_t*,recomp_context*);
void func_800732E0_82290(uint8_t*,recomp_context*);
void func_800FAE84_109E34(uint8_t*,recomp_context*);
void func_800FAD10_109CC0(uint8_t*,recomp_context*);
void func_800B84D0_C7480(uint8_t*,recomp_context*);
}
namespace bh::cheats {
namespace {
constexpr uint32_t kVehicles=0x8004DCD0, kTypes=0x80257A00, kStack=0x807BFFE0;
std::atomic_bool invincible{false}, ammunition{false}, fuel{false};
std::atomic_bool flight_enabled{false}, flight_active{false};
std::atomic_int unlocked_level{0},world_request{0};
std::atomic_uint flight_keys{0};
std::atomic_uint test_flight_keys{0};
std::atomic_uint64_t test_flight_until{0};
std::atomic_size_t current_overlay{0};
std::array<float,3> flight_position{};
gpr flight_player=0;
std::atomic_int request{0}; // -1 weapons, -2 repair, positive vehicle type
std::mutex mutex;
struct Vehicle { unsigned type; std::string name; };
std::vector<Vehicle> catalog;
unsigned catalog_revision=0;
std::string status="Start outdoor gameplay to use these tools. Cheats last for this session.";
int known_level=-1;
bool owned_slots[128]{};
gpr addr(uint32_t p) { return int32_t(p); }
bool disabled() {
    static bool off=[] { const char* v=std::getenv("BH_NO_CHEATS"); return v && *v && *v!='0'; }();
    return off;
}
void report(std::string text) {
    std::lock_guard lock(mutex);
    status=std::move(text);
    std::fprintf(stderr,"[bh-cheats] %s\n",status.c_str());
}
void queue(int command) {
    if (disabled()) { report("Cheats are disabled by BH_NO_CHEATS."); return; }
    request=command;
    report("Queued for the next outdoor gameplay tick.");
}
std::string vehicle_name(uint8_t* rdram,unsigned type) {
    const unsigned id=MEM_HU(0x1A,addr(kTypes+type*0x70));
    std::string name;
    if (id < 512) {
        const uint32_t p=MEM_W(0,addr(0x800344B4+id*8));
        if (p>=0x80000400 && p<0x80400000) for (unsigned i=0;i<64;++i) {
            const unsigned c=MEM_BU(i,addr(p));
            if (!c || c=='\n') break;
            if (c>=32 && c<127) name.push_back(char(c));
        }
    }
    return name.empty() ? "Vehicle " + std::to_string(type) : name;
}
void refresh_catalog(uint8_t* rdram) {
    const int level=MEM_W(0,addr(0x80047F90));
    if (known_level==level) return;
    known_level=level;
    std::fill(std::begin(owned_slots),std::end(owned_slots),false);
    std::vector<Vehicle> next;
    for (unsigned i=1;i<20;++i) {
        const gpr type=addr(kTypes+i*0x70);
        if (!MEM_W(0,type) || !MEM_HU(0x3A,type) || MEM_H(0x34,type)<=0 || MEM_H(0x36,type)<=0 ||
            !(MEM_W(0x4C,type)&0xFFFF0000)) continue; // omit static/cutscene-only definitions
        next.push_back({i,vehicle_name(rdram,i)});
        if (std::getenv("BH_CHEAT_TRACE")) std::fprintf(stderr,"[bh-cheats] type=%u name=%s flags=%08x size=%d,%d,%d\n",
            i,next.back().name.c_str(),uint32_t(MEM_W(0x4C,type)),MEM_H(0x34,type),MEM_H(0x36,type),MEM_H(0x38,type));
    }
    std::lock_guard lock(mutex);
    catalog=std::move(next); ++catalog_revision;
    status="Ready. Vehicles use models loaded for this level. Boats require nearby water.";
}
int height(uint8_t* rdram,recomp_context* ctx,int x,int z) {
    recomp_context call=*ctx; call.r29=addr(kStack); call.r4=x; call.r5=z;
    func_800B84D0_C7480(rdram,&call);
    return int32_t(call.r2)>>8;
}

bool clear_space(uint8_t* rdram,recomp_context* ctx,int x,int z,int radius,bool water,int& y) {
    if (std::abs(x)>27500-radius || std::abs(z)>27500-radius) return false;
    const int sea=MEM_W(0,addr(0x80222A70));
    int low=32767,high=-32768;
    for (int dz : {-radius,0,radius}) for (int dx : {-radius,0,radius}) {
        const int h=height(rdram,ctx,x+dx,z+dz);
        low=std::min(low,h); high=std::max(high,h);
    }
    if (water ? high>sea-40 : (low<=sea || high-low>60)) return false;
    y=water ? sea : high+8;
    // Conservative circles around all active vehicles and loaded building
    // footprints, including buildings beyond the current render window.
    for (int i=0;i<128;++i) {
        const gpr v=addr(kVehicles+i*0x5C);
        if (!(MEM_HU(0x20,v)&0x8000)) continue;
        const unsigned t=MEM_BU(0x1A,v);
        if (t>=20) continue;
        const int r=std::max(70,int(MEM_H(0xC,addr(kTypes+t*0x70))));
        if (std::hypot(double(x-MEM_H(0,v)),double(z-MEM_H(4,v)))<radius+r+40) return false;
    }
    for (int i=0;i<255;++i) {
        const gpr b=addr(0x80050AD8+i*0x18);
        const unsigned t=MEM_BU(6,b);
        if (t>=31 || !(MEM_W(8,b)&0x1000)) continue;
        const gpr definition=addr(0x80259090+t*0x20);
        const int r=std::max(std::abs(int(MEM_H(0x10,definition))),std::abs(int(MEM_H(0x12,definition))))/2;
        if (std::abs(x-MEM_H(0,b))<radius+r+40 && std::abs(z-MEM_H(4,b))<radius+r+40) return false;
    }
    // Active scenery props occupy the same nearby area we search for placement.
    for (int i=0;i<150;++i) {
        const gpr p=addr(0x80259D90+i*0x50);
        if (MEM_B(2,p)<0) continue;
        const int px=MEM_H(4,p), pz=MEM_H(6,p);
        if (std::hypot(double(x-px),double(z-pz))<radius+50) return false;
    }
    // Keep spawned vehicles clear of living actors as well as static scenery.
    for (int i=0;i<254;++i) {
        const gpr actor=addr(0x80048198+i*0x50);
        if (!(MEM_W(0x20,actor)&0x100000)) continue;
        if (std::hypot(double(x-MEM_H(0,actor)),double(z-MEM_H(4,actor)))<radius+180) return false;
    }
    return true;
}

void spawn(uint8_t* rdram,recomp_context* ctx,unsigned type,gpr player) {
    if (MEM_BU(0x1A,player)!=0) { report("Exit your vehicle before spawning another."); return; }
    bool loaded=false;
    { std::lock_guard lock(mutex); for (auto& v:catalog) loaded|=v.type==type; }
    if (!loaded) { report("That vehicle is not loaded in this level."); return; }
    int slot=-1;
    for (int i=127;i>0;--i) {
        const gpr v=addr(kVehicles+i*0x5C);
        if (!(MEM_HU(0x20,v)&0x8000) && (MEM_BU(0x1A,v)==0 || owned_slots[i])) { slot=i; break; }
    }
    if (slot<0) { report("No unused vehicle slots remain. Existing level vehicles were preserved."); return; }
    const gpr definition=addr(kTypes+type*0x70);
    const int radius=std::clamp(int(MEM_H(0xC,definition)),90,500);
    const bool boat=actions::classify(rdram,type)==actions::Context::Boat;
    const double yaw=MEM_H(6,player)*(6.283185307179586/65536);
    int x=0,y=0,z=0;
    bool found=false;
    for (int distance=radius+150; distance<=1800 && !found; distance+=100) {
        for (int i=0;i<24 && !found;++i) {
            const double angle=yaw+(i%2 ? 1 : -1)*((i+1)/2)*(6.283185307179586/24);
            x=MEM_H(0,player)+int(std::cos(angle)*distance);
            z=MEM_H(4,player)+int(std::sin(angle)*distance);
            found=clear_space(rdram,ctx,x,z,radius,boat,y);
        }
    }
    if (!found) { report(boat ? "No clear water nearby. Move closer to open water and try again." : "No clear, level space nearby. Move into an open area and try again."); return; }
    const gpr v=addr(kVehicles+slot*0x5C);
    MEM_B(0x1A,v)=type;
    recomp_context call=*ctx; call.r29=addr(kStack); call.r4=v;
    func_800FAE84_109E34(rdram,&call); // native per-type physics/health initialization
    for (int axis=0;axis<3;++axis) {
        const int position=axis==0 ? x : axis==1 ? y : z;
        MEM_H(axis*2,v)=position;
        MEM_W(0x4C+axis*4,v)=std::bit_cast<int32_t>(float(position));
    }
    MEM_H(6,v)=MEM_H(0xE,v)=MEM_H(6,player);
    // Native dynamic spawns join the active shield area (0x40), otherwise a
    // vehicle can render and be entered while its settling/physics is skipped.
    MEM_H(0x20,v)=(MEM_HU(0x20,v)&~0x400)|0x8043;
    MEM_B(0x46,v)=(MEM_BU(0x46,v)&0xC0)|0x3F; // native dynamically-created vehicle marker
    MEM_B(0,addr(0x80158BD0+slot))=0;
    owned_slots[slot]=true;
    func_800FAD10_109CC0(rdram,&call); // rebuild native active-vehicle list
    report("Spawned "+vehicle_name(rdram,type)+" nearby. Hold Interact while moving toward it to enter.");
}

void flight_begin(uint8_t* rdram) {
    const gpr p=MEM_W(0,addr(0x80052B34));
    const bool valid=!disabled() && flight_enabled && current_overlay==1 &&
        p>=addr(kVehicles) && p<addr(kVehicles+128*0x5C) &&
        MEM_BU(0x1A,p)==0 && MEM_W(0,addr(0x80052ADC))==1 && !MEM_W(0,addr(0x80048188));
    if (!valid) { flight_active=false;flight_player=0;return; }
    if (!flight_active || flight_player!=p) {
        for(int a=0;a<3;++a) flight_position[a]=float(MEM_H(a*2,p));
        report("Noclip: WASD fly, Space up, Ctrl down, Shift boost. Disable over clear ground.");
    }
    flight_active=true;flight_player=p;
    const unsigned keys=flight_keys.load();
    float forward=float(bool(keys&1))-float(bool(keys&2));
    float right=float(bool(keys&8))-float(bool(keys&4));
    float up=float(bool(keys&16))-float(bool(keys&32));
    const float yaw=(0x4000-MEM_H(0x48,addr(0x80160080)))*(6.28318530718f/65536);
    const float pitch=-MEM_H(0x4A,addr(0x80160080))*(6.28318530718f/65536);
    float dx=forward*std::cos(yaw)*std::cos(pitch)-right*std::sin(yaw);
    float dz=forward*std::sin(yaw)*std::cos(pitch)+right*std::cos(yaw);
    float dy=forward*std::sin(pitch)+up;
    const float norm=std::max(1.0f,std::sqrt(dx*dx+dy*dy+dz*dz));
    const float step=(keys&64 ? 300.0f : 75.0f)/norm; // units per unchanged 20 Hz tick
    flight_position[0]=std::clamp(flight_position[0]+dx*step,-32000.0f,32000.0f);
    flight_position[1]=std::clamp(flight_position[1]+dy*step,-4000.0f,12000.0f);
    flight_position[2]=std::clamp(flight_position[2]+dz*step,-32000.0f,32000.0f);
}
void flight_apply(uint8_t* rdram) {
    if (!flight_active) return;
    const gpr p=flight_player;
    for(int a=0;a<3;++a) {
        MEM_H(a*2,p)=int16_t(flight_position[a]);
        MEM_W(0x4C+a*4,p)=std::bit_cast<int32_t>(flight_position[a]);
        MEM_W(0x30+a*4,p)=0;
    }
    MEM_W(0x58,p)=0;
    MEM_H(0x12,p)=MEM_H(0x14,p)=MEM_H(0x16,p)=0;
    MEM_W(0,addr(0x80157A28)) &= ~(0x2|0x4|0x10|0x20|0x200|0x2000);
    MEM_H(0x20,p)&=~2;
}
// Let the native driver unwind its outdoor loop and reload all level assets.
// Re-enter at its original call boundary; never swap an overlay underneath a
// running native frame or simulate a completed mission to change worlds.
void world_driver(uint8_t* rdram,recomp_context* ctx) {
    const recomp_context entry=*ctx;
    do {
        const int target=world_request.exchange(0);
        if(target>=1&&target<=5) {
            MEM_W(0,addr(0x80047F90))=target;
            recomp_context init=entry;func_80007570_8170(rdram,&init);
            flight_active=false;flight_enabled=false;flight_player=0;
            report("Loading test world "+std::to_string(target)+" through the native level loader.");
        }
        *ctx=entry;func_80006DDC_79DC(rdram,ctx);
    } while(world_request.load()!=0);
}
void gameplay(uint8_t* rdram,recomp_context* ctx) {
    if(world_request.load()!=0 && MEM_W(0,addr(0x80052AD0)) && MEM_W(0,addr(0x80052ADC))==1) {
        recomp_context end=*ctx;end.r4=0;end.r5=1;func_80006DAC_79AC(rdram,&end);
    }
    flight_begin(rdram);flight_apply(rdram);
    const gpr player=MEM_W(0,addr(0x80052B34));
    if (!disabled() && player>=addr(0x80000400) && player<addr(0x803FFF00) &&
        MEM_W(0,addr(0x80052ADC))==1 && MEM_W(0,addr(0x80048188))==0) {
        refresh_catalog(rdram);
        const unsigned type=MEM_BU(0x1A,player);
        if (type<20) {
            const int command=request.exchange(0);
            if (invincible.load() || flight_active || command==-2) MEM_H(0x1C,player)=MEM_H(0x3A,addr(kTypes+type*0x70));
            if (type && (fuel.load() || command==-2)) MEM_H(0x3C,player)=MEM_BU(0x61,addr(kTypes+type*0x70))<<8;
            if (command==-1) {
                recomp_context call=*ctx;call.r29=addr(kStack);
                func_800732E0_82290(rdram,&call);
                report("Granted this level's weapon set and ammunition.");
            } else if (command==-2) report("Health and fuel restored.");
            else if (command>0) spawn(rdram,ctx,command,player);
            if (ammunition.load()) {
                for (int i=0;i<7;++i) {
                    const unsigned item=MEM_BU(i,addr(0x80048138));
                    if (item>=2 && item<20) MEM_H(item*2,addr(0x80048140))=MEM_H(item*2,addr(0x80140D40));
                }
            }
        }
    }
    func_80071F28_80ED8(rdram,ctx);
    flight_apply(rdram);
    // Repeatable renderer regression scenario, opt-in for disposable profiles.
    static const bool test_bridge=std::getenv("BH_HD_TEST_BRIDGE") != nullptr;
    static unsigned normal_ticks=0;
    if (test_bridge && MEM_W(0,addr(0x80047F90))==1 && MEM_W(0,addr(0x80052ADC))==1 && ++normal_ticks==60) {
        recomp_context test=*ctx;test.r29=addr(kStack);
        test.r4=addr(0x802D52C4);test.r5=1;test.r6=1;
        std::fprintf(stderr,"[bh-hd] test: starting native Greece bridge cutscene\n");
        func_800EFEB4_FEE64(rdram,&test);
    }
}
void damage(uint8_t* rdram,recomp_context* ctx) {
    if (!disabled() && (invincible.load() || flight_active.load()) && ctx->r4==MEM_W(0,addr(0x80052B34)) && int16_t(ctx->r5)>0) return;
    func_80123E90_132E40(rdram,ctx);
}
}

void install(){recomp::overlays::add_loaded_function(int32_t(0x80006DDC),world_driver);}
void request_world(int level,bool restoring_state){
    if(level<1||level>5)return;
    if(!restoring_state && savestates::operation_pending()) {report("Finish the savestate operation before changing worlds.");return;}
    world_request=level;
    report("Queued world "+std::to_string(level)+". Close the settings menu to continue; changing worlds starts that world fresh.");
}
bool noclip_active() { return flight_active.load(); }
bool noclip_player(uint8_t* rdram,int64_t p) { return flight_active && p==MEM_W(0,addr(0x80052B34)); }
void state_restored() { flight_active=false;flight_player=0;known_level=-1; }
void process_test_commands();
void poll(bool blocked) {
    process_test_commands();
    const auto* keys=SDL_GetKeyboardState(nullptr);
    unsigned mask=0;
    if (!blocked) {
        const SDL_Scancode bindings[]={SDL_SCANCODE_W,SDL_SCANCODE_S,SDL_SCANCODE_A,SDL_SCANCODE_D,
            SDL_SCANCODE_SPACE,SDL_SCANCODE_LCTRL,SDL_SCANCODE_LSHIFT};
        for(unsigned i=0;i<7;++i) if(keys[bindings[i]]) mask|=1u<<i;
        if(keys[SDL_SCANCODE_RCTRL]) mask|=32;
        if(keys[SDL_SCANCODE_RSHIFT]) mask|=64;
    }
    if(SDL_GetTicks64()<test_flight_until.load()) mask=test_flight_keys.load();
    flight_keys=mask;
}
void frame(uint8_t* rdram,recomp_context*) {
    if(disabled()) return;
    // The native progression number is cumulative. Reapply after a file load,
    // without writing EEPROM or changing completion/objective flags.
    const int unlock=unlocked_level.load();
    if(unlock>0 && unlock<=5) MEM_W(0,addr(0x80047FA0))=std::max(int(MEM_W(0,addr(0x80047FA0))),unlock);
}
void process_test_commands() {
    if(disabled()) return;
    // Opt-in local test command file: no network listener or production polling.
    static const char* path=std::getenv("BH_DEBUG_COMMANDS");
    if(!path) return;
    static unsigned tick=0; if(++tick%4) return;
    static uint64_t last=0;
    std::ifstream input(path); uint64_t sequence=0;std::string command;
    if(!(input>>sequence>>command) || sequence<=last) return;
    last=sequence;int value=0;input>>value;
    if(command=="unlock") unlocked_level=std::clamp(value,0,5);
    else if(command=="world") request_world(value);
    else if(command=="noclip") flight_enabled=value!=0;
    else if(command=="invincible") invincible=value!=0;
    else if(command=="weapons") queue(-1);
    else if(command=="spawn") queue(value);
    else if(command=="save") savestates::request_save(value-1);
    else if(command=="load") savestates::request_load(value-1);
#if BH_WITH_FRONTEND
    else if(command=="menu") {
        if(value==0) recompui::config::close();
        else {
            auto c=recompui::config::get_config_context_id();c.open();
            recompui::config::set_tab(value==1?"cheats":"savestate");c.close();recompui::config::open();
        }
    }
#endif
    else if(command=="pad") {
        float x=0,y=0;unsigned milliseconds=0;input>>x>>y>>milliseconds;
        bh::test_pad(uint16_t(value),x,y,milliseconds);
    }
    else if(command=="look") {
        float y=0;unsigned milliseconds=0;input>>y>>milliseconds;
        modern_controls::test_look(float(value),y,milliseconds);
    }
    else if(command=="character") daisy::request_test(value);
    else if(command=="fly") { /* Flight input is normally SDL; tests use a timed override. */
        unsigned milliseconds=0;input>>milliseconds;
        test_flight_keys=unsigned(value)&127;test_flight_until=SDL_GetTicks64()+std::min(milliseconds,30000u);
    }
    std::fprintf(stderr,"[bh-debug] command %llu %s %d\n",(unsigned long long)sequence,command.c_str(),value);
}
void overlay_loaded(size_t id) {
    if(id<3) { current_overlay=id;flight_active=false;flight_player=0; }
    if (id<3) {
        request=0;known_level=-1;
        std::lock_guard lock(mutex);catalog.clear();++catalog_revision;
        status="Start outdoor gameplay to use these tools. Cheats last for this session.";
    }
    if (id!=1) return;
    // Snapshot world changes still need the native-loop exit when cheats are off.
    recomp::overlays::add_loaded_function(int32_t(0x80071F28),gameplay);
    if(!disabled()) recomp::overlays::add_loaded_function(int32_t(0x80123E90),damage);
}

#if BH_WITH_FRONTEND
namespace {
class CheatsPage : public recompui::Element {
    recompui::Label* message=nullptr;
    std::vector<std::pair<recompui::Toggle*,std::atomic_bool*>> toggles;
    recompui::Element* vehicles=nullptr;
    unsigned revision=~0U;
    int selected=0;
    std::string last_message;
    void process_event(const recompui::Event& event) override {
        if (event.type!=recompui::EventType::Update) return;
        for(auto [toggle,flag]:toggles) toggle->set_checked(flag->load());
        std::vector<Vehicle> list; std::string text; unsigned version;
        { std::lock_guard lock(mutex);list=catalog;text=status;version=catalog_revision; }
        if (text!=last_message) { message->set_text(text);last_message=text; }
        if (version!=revision) {
            revision=version; vehicles->clear_children(); selected=0;
            auto context=recompui::get_current_context();
            std::vector<recompui::SelectOption> options;
            for (const auto& v:list) options.emplace_back(v.name,std::to_string(v.type));
            if (!list.empty()) {
                selected=list.front().type;
                auto select=context.create_element<recompui::Select>(vehicles,options,std::to_string(selected));
                select->add_change_callback([this](recompui::SelectOption& option,int) { selected=std::stoi(option.value); });
                auto button=context.create_element<recompui::Button>(vehicles,"Spawn Vehicle Nearby",recompui::ButtonStyle::Primary);
                button->set_margin_top(12);
                button->add_pressed_callback([this] { if (selected) queue(selected); });
            }
        }
        queue_update();
    }
    std::string_view get_type_name() override { return "CheatsPage"; }
public:
    CheatsPage(recompui::ResourceId rid,recompui::Element* parent) : Element(rid,parent,recompui::Events(recompui::EventType::Update),"div",false) {
        using namespace recompui;
        set_padding(24);set_height(100,Unit::Percent);set_overflow_y(Overflow::Auto);
        set_as_navigation_container(NavigationType::Vertical);
        auto context=get_current_context();
        auto title=context.create_element<Label>(this,"Cheats and Vehicle Spawner",LabelStyle::Large);
        title->set_margin_bottom(12);
        for (auto pair : {std::pair{"Invincibility (Adam and current vehicle)",&invincible},
                          std::pair{"Infinite Ammunition",&ammunition}, std::pair{"Infinite Fuel",&fuel},
                          std::pair{"Noclip Flight (on foot, outdoors)",&flight_enabled}}) {
            auto row=context.create_element<Element>(this);row->set_display(Display::Flex);
            row->set_align_items(AlignItems::Center);row->set_gap(16);row->set_margin_bottom(12);
            auto toggle=context.create_element<Toggle>(row);toggle->set_checked(pair.second->load());toggles.emplace_back(toggle,pair.second);
            toggle->add_checked_callback([flag=pair.second](bool on) { *flag=on; });
            context.create_element<Label>(row,pair.first,LabelStyle::Normal);
        }
        auto buttons=context.create_element<Element>(this);buttons->set_display(Display::Flex);buttons->set_gap(12);buttons->set_margin_bottom(18);
        auto weapons=context.create_element<Button>(buttons,"Give Level Weapons",ButtonStyle::Secondary);
        weapons->add_pressed_callback([] { queue(-1); });
        auto repair=context.create_element<Button>(buttons,"Restore Health / Fuel",ButtonStyle::Secondary);
        repair->add_pressed_callback([] { queue(-2); });
        auto hint=context.create_element<Label>(this,"Noclip: WASD fly, Space / Ctrl rise / descend, Shift boost. Mouse controls direction.",LabelStyle::Normal);
        hint->set_margin_bottom(16);
        auto levels=context.create_element<Element>(this);levels->set_display(Display::Flex);levels->set_flex_direction(FlexDirection::Column);levels->set_gap(8);levels->set_margin_bottom(12);
        const char* names[]={"Greece","Java","America","Siberia","Comet"};
        for(int i=0;i<5;++i) {
            auto button=context.create_element<Button>(levels,std::string("Unlock ")+names[i],ButtonStyle::Secondary);
            button->add_pressed_callback([i] { unlocked_level=std::max(unlocked_level.load(),i+1);
                report("Unlocked through "+std::string(std::array{"Greece","Java","America","Siberia","Comet"}[i])+". Choose Replay Level in the game's file menu, or Start Unlocked World below."); });
        }
        auto travel=context.create_element<Element>(this);travel->set_display(Display::Flex);travel->set_gap(12);travel->set_margin_bottom(12);
        std::vector<SelectOption> world_options;for(int i=0;i<5;++i)world_options.emplace_back(names[i],std::to_string(i+1));
        auto world=std::make_shared<int>(1);
        auto world_select=context.create_element<Select>(travel,world_options,"1");world_select->add_change_callback([world](SelectOption& o,int){*world=std::stoi(o.value);});
        auto go=context.create_element<Button>(travel,"Start Unlocked World",ButtonStyle::Secondary);
        go->add_pressed_callback([world]{if(*world==1||unlocked_level.load()>=*world)request_world(*world);else report("Unlock this world first. Starting a world resets its current progress.");});
        auto note=context.create_element<Label>(this,"Unlocks include earlier worlds and can be included in normal game saves. Starting a world resets its current progress.",LabelStyle::Normal);note->set_margin_bottom(18);
        vehicles=context.create_element<Element>(this);vehicles->set_margin_bottom(18);
        message=context.create_element<Label>(this,"",LabelStyle::Normal);
        queue_update();
    }
};
}
#endif
void create_tab() {
#if BH_WITH_FRONTEND
    recompui::config::create_tab("Cheats","cheats",[](recompui::ContextId context,recompui::Element* parent) {
        context.create_element<CheatsPage>(parent);
    });
#endif
}
}
