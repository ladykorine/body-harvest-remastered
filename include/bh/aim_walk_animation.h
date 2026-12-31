#pragma once

#include <cstdint>
#include "recomp.h"

namespace bh::aim_walk_animation {
void reset();
void update(uint8_t* rdram, const recomp_context* context, int32_t player,
            bool walking, bool can_blend, int8_t stick_x, int8_t stick_y);
// The pose substitution lasts only for Adam's draw. Weapon logic and animation
// cursors always see the original pose, including after caller-saved clobbers.
bool apply(uint8_t* rdram, int32_t player);
void restore(uint8_t* rdram);
} // namespace bh::aim_walk_animation
