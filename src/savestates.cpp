// Safe-point outdoor snapshots, not emulator RAM/stack dumps. The game is
// cooperative: this hook cannot race another emulated game thread. Graphics
// workers are fenced separately; their queues, task buffers and audio stay live.
#include "bh/savestates.h"
#include "bh/daisy.h"
#include "bh/state_file.h"
#include "bh/cheats.h"
#include "bh/modern_controls.h"
#include "bh/video_options.h"
#include "bh/renderer.h"
#include "recomp.h"
#include <librecomp/overlays.hpp>
#include <librecomp/game.hpp>
#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <future>
#include <mutex>
#include <string>
#if BH_WITH_FRONTEND
#include <recompui/config.h>
#include <elements/ui_label.h>
#include <elements/ui_button.h>
#endif
extern "C" void func_80018D58_19958(uint8_t*,recomp_context*);
extern "C" void func_800E87C8_F7778(uint8_t*,recomp_context*);
namespace bh::savestates {
namespace {
std::mutex mutex;
std::array<std::string,10> descriptions;
std::string status="Choose a slot to save or load. Close the menu to apply it.";
std::atomic_bool busy{false};
std::atomic_int request{0}; // save 1..10, load -1..-10
std::atomic_size_t overlay{0};
std::atomic_uint transition_generation{0};
std::atomic_bool loading_world{false};
std::future<void> io;
std::unique_ptr<states::Snapshot> loaded;
const char* names[]={"?","Greece","Java","America","Siberia","Comet"};
gpr addr(uint32_t p){return int32_t(p);}
bool disabled(){static bool off=std::getenv("BH_NO_SAVESTATES")!=nullptr;return off;}
std::filesystem::path path(int slot){return recomp::get_config_path()/"savestates"/("slot-"+std::to_string(slot+1)+".bhstate");}
void report(std::string message){std::lock_guard lock(mutex);status=std::move(message);std::fprintf(stderr,"[bh-state] %s\n",status.c_str());}
std::string describe(const states::Snapshot& s){
    const time_t stamp=s.timestamp;std::tm time{};
#ifdef _WIN32
    localtime_s(&time,&stamp);
#else
    localtime_r(&stamp,&time);
#endif
    char date[40]{};std::strftime(date,sizeof(date),"%Y-%m-%d %H:%M:%S",&time);
    return std::string(names[s.level])+" — "+date;
}
states::Snapshot read(int slot){
    const auto file=path(slot);
    if(!std::filesystem::exists(file))throw std::runtime_error("Slot is empty");
    if(std::filesystem::file_size(file)!=states::header_size+states::payload_size)throw std::runtime_error("Incompatible savestate size");
    std::ifstream input(file,std::ios::binary);std::vector<uint8_t> bytes(states::header_size+states::payload_size);
    if(!input.read(reinterpret_cast<char*>(bytes.data()),bytes.size()))throw std::runtime_error("Could not read savestate");
    return states::decode(bytes);
}
std::array<uint32_t,5> layout(uint8_t* rdram){
    return {uint32_t(MEM_W(0,addr(0x8006AA68))),uint32_t(MEM_W(0,addr(0x8006AA6C))),
        uint32_t(MEM_W(0,addr(0x8006AA70))),uint32_t(MEM_W(0,addr(0x8006AA74))),
        uint32_t(MEM_W(0,addr(0x8014F8A0)))};
}
bool safe(uint8_t* rdram,bool after_world_load=false){
    const uint32_t p=MEM_W(0,addr(0x80052B34));
    const int mode=MEM_W(0,addr(0x80052ADC));
    return overlay==1 && (mode==1 || (after_world_load && (mode==3 || mode==11))) && !MEM_W(0,addr(0x80048188)) &&
        (after_world_load || (!MEM_W(0,addr(0x8016017C)) && MEM_HU(0,addr(0x800476A2)))) && MEM_W(0,addr(0x80052AD0)) &&
        p>=0x8004DCD0 && p<0x80050AD0 && (p-0x8004DCD0)%0x5C==0;
}
void save(int slot,uint8_t* rdram){
    states::Snapshot state;state.level=MEM_W(0,addr(0x80047F90));state.layout=layout(rdram);state.character=daisy::selected()?2:1;
    state.timestamp=std::chrono::system_clock::to_time_t(std::chrono::system_clock::now());
    { bh::RdramSnapshotGuard guard;state.bytes=states::capture(rdram); }
    report("Writing slot "+std::to_string(slot+1)+"…");
    io=std::async(std::launch::async,[slot,state=std::move(state)] {
        try {
            const auto file=path(slot);auto temporary=file;temporary+=".tmp";
            std::filesystem::create_directories(file.parent_path());
            const auto bytes=states::encode(state);
            { std::ofstream output(temporary,std::ios::binary|std::ios::trunc);
              output.write(reinterpret_cast<const char*>(bytes.data()),bytes.size());output.flush();
              if(!output)throw std::runtime_error("Savestate write failed; existing slot preserved"); }
            // Atomic replacement on the supported Linux host. Never delete the
            // existing slot first; platforms unable to replace it report failure.
            std::filesystem::rename(temporary,file);
            {std::lock_guard lock(mutex);descriptions[slot]=describe(state);}
            report("Saved slot "+std::to_string(slot+1)+" ("+names[state.level]+").");
        } catch(const std::exception& e){report(e.what());}
        busy=false;
    });
}
void boundary(uint8_t* rdram,recomp_context* ctx){
    int command=request.exchange(0);
    if(command<0 && loading_world) {
        std::lock_guard lock(mutex);
        if(loaded && (loaded->level!=uint32_t(MEM_W(0,addr(0x80047F90))) || !safe(rdram,true))) {request=command;command=0;}
    }
    if(command){
        try {
            if(!safe(rdram,loading_world))throw std::runtime_error("Save/load requires normal outdoor gameplay. Close dialogue or cutscenes first.");
            if(command>0)save(command-1,rdram);
            else {
                std::unique_ptr<states::Snapshot> state;
                {std::lock_guard lock(mutex);state=std::move(loaded);}
                if(!state)throw std::runtime_error("No validated savestate ready");
                if(state->level!=uint32_t(MEM_W(0,addr(0x80047F90)))) {
                    const int level=state->level;
                    {std::lock_guard lock(mutex);loaded=std::move(state);}
                    loading_world=true;request=command;bh::cheats::request_world(level,true);
                    report(std::string("Loading ")+names[level]+" before restoring slot "+std::to_string(-command)+"…");
                    func_800E87C8_F7778(rdram,ctx);return;
                }
                if(state->layout!=layout(rdram))throw std::runtime_error("World asset layout differs. Restart this level outdoors before loading.");
                // The absolute OS clock keeps running. Restore elapsed game time,
                // but retain its current reference to avoid adding the load gap.
                const int32_t clock=MEM_W(0,addr(0x80149444));
                { bh::RdramSnapshotGuard guard;states::restore(rdram,state->bytes); }
                MEM_W(0,addr(0x80149444))=clock;
                // The native loader may still have input gated for its intro.
                // Snapshots are accepted only from interactive outdoor play.
                MEM_H(0,addr(0x800476A2))=1;
                // Dialogue is core UI/audio state, deliberately outside the
                // snapshot. Clear its old return mode and pending speech via
                // the native reset before drawing the restored world.
                recomp_context dialogue=*ctx;func_80018D58_19958(rdram,&dialogue);
                bh::modern_controls::state_restored();bh::cheats::state_restored();bh::video::state_restored();
                bh::daisy::state_restored(rdram,state->character);
                report("Loaded slot "+std::to_string(-command)+" ("+names[state->level]+").");busy=false;loading_world=false;
            }
        } catch(const std::exception& e){report(e.what());busy=false;loading_world=false;std::lock_guard lock(mutex);loaded.reset();}
    }
    func_800E87C8_F7778(rdram,ctx);
}
}
bool operation_pending(){return busy.load();}
void request_save(int slot){
    if(disabled()){report("Savestates disabled by BH_NO_SAVESTATES.");return;}
    if(slot<0||slot>=10)return;
    if(overlay!=1){report("Enter outdoor gameplay before saving.");return;}
    if(busy.exchange(true)){report("A savestate operation is already in progress.");return;}
    report("Saving slot "+std::to_string(slot+1)+" at the next gameplay boundary…");request=slot+1;
}
void request_load(int slot){
    if(disabled()){report("Savestates disabled by BH_NO_SAVESTATES.");return;}
    if(slot<0||slot>=10)return;
    if(overlay!=1){report("Enter outdoor gameplay before loading.");return;}
    if(busy.exchange(true)){report("A savestate operation is already in progress.");return;}
    report("Reading and validating slot "+std::to_string(slot+1)+"…");
    const auto generation=transition_generation.load();
    io=std::async(std::launch::async,[slot,generation]{
        try {auto state=std::make_unique<states::Snapshot>(read(slot));
            std::lock_guard lock(mutex);
            if(generation!=transition_generation.load())throw std::runtime_error("Scene changed while reading; load cancelled.");
            loaded=std::move(state);request=-slot-1;
        } catch(const std::exception& e){report(e.what());busy=false;}
    });
}
void overlay_loaded(size_t id){
    bool cancelled=false;
    if(id<3) {
        std::lock_guard lock(mutex);overlay=id;++transition_generation;
        if(id!=1 && !loading_world && request.exchange(0)) {loaded.reset();busy=false;cancelled=true;}
    }
    if(cancelled) report("Savestate request cancelled by a scene transition.");
    if(id==1&&!disabled())recomp::overlays::add_loaded_function(int32_t(0x800E87C8),boundary);
}
#if BH_WITH_FRONTEND
namespace {
class Page:public recompui::Element{
    std::array<recompui::Label*,10> labels{};
    recompui::Label* message=nullptr;std::array<std::string,10> old{};std::string previous;
    void process_event(const recompui::Event& event)override{
        if(event.type!=recompui::EventType::Update)return;
        {std::lock_guard lock(mutex);
         for(int i=0;i<10;++i)if(old[i]!=descriptions[i]){old[i]=descriptions[i];labels[i]->set_text("Slot "+std::to_string(i+1)+" · "+old[i]);}
         if(previous!=status){previous=status;message->set_text(status);}}
        queue_update();
    }
    std::string_view get_type_name()override{return "SavestatePage";}
public:
    Page(recompui::ResourceId rid,recompui::Element* parent):Element(rid,parent,recompui::Events(recompui::EventType::Update),"div",false){
        using namespace recompui;set_padding(24);set_height(100,Unit::Percent);set_overflow_y(Overflow::Auto);set_as_navigation_container(NavigationType::Vertical);
        auto c=get_current_context();c.create_element<Label>(this,"Savestate",LabelStyle::Large);
        auto note=c.create_element<Label>(this,"10 outdoor gameplay slots. Saves include world progress, enemies, vehicles and inventory. Load from outdoor gameplay; other worlds reload automatically. Audio and display frames are regenerated. Saving replaces that slot.",LabelStyle::Normal);note->set_margin_bottom(14);
        message=c.create_element<Label>(this,"",LabelStyle::Normal);message->set_margin_bottom(14);
        for(int i=0;i<10;++i){
            auto row=c.create_element<Element>(this);row->set_display(Display::Flex);row->set_align_items(AlignItems::Center);row->set_gap(12);row->set_margin_bottom(10);
            labels[i]=c.create_element<Label>(row,"",LabelStyle::Normal);labels[i]->set_flex_grow(1);
            auto save=c.create_element<Button>(row,"Save",ButtonStyle::Secondary);save->add_pressed_callback([i]{request_save(i);});
            auto load=c.create_element<Button>(row,"Load",ButtonStyle::Primary);load->add_pressed_callback([i]{request_load(i);});
        }queue_update();
    }
};
}
#endif
void create_tab(){
    for(int i=0;i<10;++i){try{descriptions[i]=describe(read(i));}catch(...){std::error_code error;descriptions[i]=std::filesystem::exists(path(i),error)?"Incompatible / damaged":"Empty";}}
#if BH_WITH_FRONTEND
    recompui::config::create_tab("Savestate","savestate",[](recompui::ContextId c,recompui::Element* parent){c.create_element<Page>(parent);});
#endif
}
}
