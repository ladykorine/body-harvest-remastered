#pragma once
#include <cstddef>
#include "recomp.h"

namespace bh::starting_weapons {
void set_enabled(bool enabled);
void install();
void overlay_loaded(size_t id);
// Chained by modern_controls so both features retain their native hooks.
void player_update(uint8_t* rdram, recomp_context* ctx);
void targeting_update(uint8_t* rdram, recomp_context* ctx);
}
