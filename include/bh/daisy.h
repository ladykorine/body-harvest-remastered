#pragma once
#include <cstddef>
#include "recomp.h"

namespace bh::daisy {
// Reserved between the HUD identity matrix and the HD terrain bridge scratch.
inline constexpr uint32_t player_model = 0x00791000;
inline constexpr uint32_t map_player_model = 0x00791200;
void install();
void overlay_loaded(size_t id);
void frame(uint8_t* rdram, recomp_context* ctx);
bool selected();
bool modal_open();
float movement_scale();
void request_test(int command);
void state_restored(uint8_t* rdram, unsigned character);
void indoor_movement(uint8_t* rdram, recomp_context* ctx);
void vehicle_draw(uint8_t* rdram, recomp_context* ctx);
void player_draw(uint8_t* rdram, recomp_context* ctx, bool indoor);
}
