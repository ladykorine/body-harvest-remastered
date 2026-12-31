#pragma once
#include <algorithm>
#include <array>
#include <cstdint>

namespace bh::hd {
// Native waves use signed remainder (negative odd values give -1), not a
// parity bit. Rows run toward -Z, and their phase is relative to the grid center.
inline int water_phase_slot(int x,int z,int center_z) {
    const int column=(x-256)/512+5;
    const int row=2*(center_z/512)+4-(z-256)/512;
    return (column%2+1)*3+(row%2+1);
}
inline int water_surface_y(int x,int z,int center_z,int floor,int level,
                           const std::array<int16_t,9>& cosine) {
    const int amplitude=std::max(0,level-floor)/10;
    // Match the cartridge's quantized cosine and truncation to whole units.
    return level+int((double(cosine[water_phase_slot(x,z,center_z)])/32768.0)*amplitude);
}
} // namespace bh::hd
