#pragma once

#include <cstddef>

namespace bh::video {
void set_disable_lod(bool enabled);
void set_draw_distance(double percent);
void set_object_draw_distance(double percent);
void set_shoulder_camera(bool enabled);
void install();
void overlay_loaded(size_t id);
void state_restored();
}
