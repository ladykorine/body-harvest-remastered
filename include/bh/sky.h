#pragma once
#include <array>
#include <cmath>
#include <cstdint>
#include <memory>
namespace RT64 { struct State; }
namespace bh::sky {
inline constexpr uint64_t kShadeCombine=0xFFFE793C00FFFFFFULL;
inline constexpr uint64_t kDecalCombine=0xFFFCF27900FFFFFFULL;
// Orthographic triangles still need G_TP_PERSP to avoid RT64's half-UV
// correction. With w=1 this does not distort the panorama.
inline constexpr uint32_t kOtherHigh=(1U<<19)|(2U<<14)|(2U<<12);
inline constexpr uint32_t kOtherLow=0x00552048U; // opaque, no depth test/write
inline uint8_t fill_channel(uint8_t value) {
    const unsigned five=value>>3;return uint8_t((five<<3)|(five>>2));
}

// Runtime panorama parameters, captured at the cartridge's image draw call.
// The user's ROM remains the sole source of sky images and palettes.
struct Frame {
    uint32_t image=0, palette=0;
    int width=0, height=0, level=0;
    float x=0, y=0, scale_x=0, scale_y=0;
    std::array<uint8_t,3> top{}, bottom{};
    uint32_t identity=0;
};
inline bool valid(const Frame& f) {
    return f.image>=0x80000400U && f.image<=0x803C0000U &&
        f.palette>=0x80000400U && f.palette<=0x803FFC00U &&
        f.width==320 && f.height==128 && f.level>=1 && f.level<=5 &&
        std::isfinite(f.x) && std::isfinite(f.y) &&
        std::isfinite(f.scale_x) && std::isfinite(f.scale_y) &&
        f.scale_x>=1 && f.scale_x<=4 && f.scale_y>=.25f && f.scale_y<=4 &&
        std::abs(f.x)<=1280 && std::abs(f.y)<=4096;
}
// Unwrap the scrolling panorama before interpolating its shared transform.
// All tiles, including newly visible ones, use this one transform. Camera cuts
// and restored/world-changed states get a new identity instead of a long sweep.
struct Motion {
    float previous_x=0, previous_y=0, continuous_x=0, period=0;
    int level=0;
    uint32_t epoch=0;
    void reset() { level=0; }
    void apply(Frame& f) {
        const float next_period=f.width*f.scale_x;
        float dx=std::remainder(f.x-previous_x,next_period);
        if(level!=f.level || period!=next_period || std::abs(dx)>96 ||
           std::abs(f.y-previous_y)>64 || std::abs(continuous_x)>100000) {
            continuous_x=f.x; ++epoch;
        } else continuous_x+=dx;
        previous_x=f.x;previous_y=f.y;period=next_period;level=f.level;
        f.x=continuous_x;f.identity=0x53000000U|(epoch&0xFFFFFFU);
    }
};
void install();
void reset();
std::shared_ptr<const Frame> consume(uint32_t token);
void render(RT64::State* state,uint32_t token);
} // namespace bh::sky
