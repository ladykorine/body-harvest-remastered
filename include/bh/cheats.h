#pragma once
#include <cstddef>
#include <cstdint>
#include "recomp.h"
namespace bh::cheats {
void overlay_loaded(size_t id);
void create_tab();
void install();
void request_world(int level, bool restoring_state = false);
void poll(bool blocked); // window thread
void frame(uint8_t* rdram, recomp_context* ctx); // scheduler thread, after pad sample
bool noclip_active(); // current outdoor on-foot flight
bool noclip_player(uint8_t* rdram, int64_t player);
void state_restored();
}
