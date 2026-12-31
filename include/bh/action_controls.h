#pragma once
#include <cstdint>
#include <cstddef>

namespace bh::actions {
enum class Context { Foot, Ground, Boat, Helicopter, Aircraft, Alpha, Indoor, Menu };
struct LookInput { float x = 0, y = 0; bool moving = false; };
void configure_defaults();
void set_enabled(bool enabled);
bool enabled();
void set_vehicle_steering(bool enabled);
bool vehicle_steering();
void poll(bool blocked, uint32_t mouse_buttons);
bool get_input(uint16_t* buttons, float* x, float* y);
LookInput consume_frame();
void update_context(uint8_t* rdram, size_t overlay);
Context classify(uint8_t* rdram, unsigned type);
Context context();
}
