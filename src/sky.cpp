// Capture the native sky's parameters; replace only its display-list output.
// Calling the original first retains its Java story gate and game-side effects.
#include "bh/sky.h"
#include "recomp.h"
#include "librecomp/overlays.hpp"
#include <bit>
#include <cstdlib>
#include <mutex>
#include <unordered_map>
extern "C" void func_800069FC_75FC(uint8_t*,recomp_context*);
extern "C" void func_80005C5C_685C(uint8_t*,recomp_context*);
namespace bh::sky {
namespace {
Frame* capturing=nullptr;
Motion motion;
std::mutex mutex;
std::unordered_map<uint32_t,std::shared_ptr<const Frame>> pending;
uint32_t serial=0;
gpr address(uint32_t p) { return int32_t(p); }
void image_hook(uint8_t* rdram,recomp_context* ctx) {
    if(capturing && uint32_t(ctx->r4)==0x802CA8D0U && ctx->r5==2 && ctx->r6==1 && ctx->r7==8 &&
       MEM_W(40,ctx->r29)!=0) {
        auto& f=*capturing;
        f.image=ctx->r4;f.palette=MEM_W(40,ctx->r29);
        f.x=MEM_W(16,ctx->r29);f.y=MEM_W(20,ctx->r29);
        f.width=MEM_W(24,ctx->r29);f.height=MEM_W(28,ctx->r29);
        f.scale_x=std::bit_cast<float>(uint32_t(MEM_W(32,ctx->r29)));
        f.scale_y=std::bit_cast<float>(uint32_t(MEM_W(36,ctx->r29)));
    }
    func_80005C5C_685C(rdram,ctx);
}
void sky_hook(uint8_t* rdram,recomp_context* ctx) {
    const uint32_t start=MEM_W(0,address(0x8005BB2C));
    Frame f;
    capturing=&f;
    func_800069FC_75FC(rdram,ctx);
    capturing=nullptr;
    f.level=MEM_W(0,address(0x80047F90));
    const uint32_t end=MEM_W(0,address(0x8005BB2C));
    if(!valid(f) || start<0x80000400U || start>0x803FFFF0U ||
       end<start || end>0x803FFFF0U || end-start>0x10000 || ((start|end)&7)) { motion.reset();return; }
    for(int c=0;c<3;++c) {
        f.top[c]=fill_channel(MEM_BU(c,address(0x80047740)));
        f.bottom[c]=fill_channel(MEM_BU(c,address(0x8004773C)));
    }
    motion.apply(f);
    uint32_t token;
    {
        std::lock_guard lock(mutex);
        token=++serial;
        // Bounded even if a frame is discarded by the renderer during a reset.
        pending.erase(token-16);
        pending[token]=std::make_shared<const Frame>(f);
    }
    // Keep the native state commands, including its final one-cycle/shade
    // setup and color-target switch after the depth clear. Only remove the
    // old fills/rectangles; dropping the state commands breaks world drawing.
    for(uint32_t pc=start;pc<end;pc+=8) {
        const unsigned op=uint32_t(MEM_W(0,address(pc)))>>24;
        if(op==0xF6 || op==0xE4 || op==0xE5) {
            const unsigned count=op==0xF6?1:3;
            for(unsigned i=0;i<count && pc<end;++i,pc+=8) {
                MEM_W(0,address(pc))=0;MEM_W(4,address(pc))=0;
            }
            pc-=8;
        }
    }
    MEM_W(0,address(end))=0x00004848U;MEM_W(4,address(end))=token;
    MEM_W(0,address(0x8005BB2C))=end+8;
}
}
void install() {
    const char* off=std::getenv("BH_NO_SKY_INTERPOLATION");
    if(off && *off && *off!='0') return;
    recomp::overlays::add_loaded_function(int32_t(0x800069FC),sky_hook);
    recomp::overlays::add_loaded_function(int32_t(0x80005C5C),image_hook);
}
void reset() { motion.reset(); }
std::shared_ptr<const Frame> consume(uint32_t token) {
    std::lock_guard lock(mutex);const auto i=pending.find(token);
    if(i==pending.end()) return {};
    auto f=std::move(i->second);pending.erase(i);return f;
}
} // namespace bh::sky
