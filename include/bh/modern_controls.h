#pragma once

#include <cstddef>
#include <cstdint>
#include <SDL.h>

namespace bh::modern_controls {

void set_enabled(bool enabled);
void set_sensitivity(double percent);
void set_invert_y(bool inverted);
void set_snappy_movement(bool enabled);
void set_move_and_shoot(bool enabled);

// SDL operations run on the window thread. Game hooks consume a synchronized
// snapshot once per simulation frame, never once per controller read.
void init(SDL_Window* window);
void poll(bool menu_open);
void shutdown();
void state_restored();
// Opt-in BH_DEBUG_COMMANDS input, expressed in mouse counts per game tick.
void test_look(float dx,float dy,unsigned milliseconds);
uint16_t mouse_buttons();
void install();
void overlay_loaded(size_t id);

}  // namespace bh::modern_controls
