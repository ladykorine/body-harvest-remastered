#pragma once
#include <cstddef>
#include <cstdint>
namespace bh::indoor {
bool available(uint8_t* rdram);
void sample(uint8_t* rdram, bool active, double dx, double dy, float stick_x, float stick_y, double sensitivity, bool invert_y);
void overlay_loaded(size_t id);
void state_restored();
bool projection_active();
float field_of_view();
}
