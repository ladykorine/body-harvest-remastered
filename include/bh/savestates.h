#pragma once
#include <cstddef>
namespace bh::savestates {
void create_tab();
bool operation_pending();
void overlay_loaded(size_t id);
void request_save(int slot);
void request_load(int slot);
}
