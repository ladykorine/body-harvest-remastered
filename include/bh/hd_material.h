#pragma once
#include <cstdint>
namespace bh::hd {
// RT64 ColorCombiner.L is the command's first word, H its second. RDP::setCombine
// takes that internal packing, which reverses the usual printed GBI word order.
inline constexpr uint64_t kTerrainCombine = (uint64_t(0xFFFE793C) << 32) | 0x00FFFFFF;
// G_CC_MODULATEI / G_CC_PASS2: texture RGB times the native terrain shade.
inline constexpr uint64_t kTexturedTerrainCombine = (uint64_t(0x88FFF838) << 32) | 0x00127FFF;
}
