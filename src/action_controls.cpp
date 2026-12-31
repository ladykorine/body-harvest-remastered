#include "bh/action_controls.h"
#include "bh/daisy.h"
#include <algorithm>
#include <array>
#include <atomic>
#include <cstdlib>
#include <mutex>
#include "recomp.h"
#if BH_WITH_FRONTEND
#include <recompinput/input_mapping.h>
#include <recompinput/input_state.h>
#include <recompinput/profiles.h>
#endif

namespace bh::actions {
namespace {
// Builds without the profile frontend keep their existing direct input path.
std::atomic_bool use_actions{bool(BH_WITH_FRONTEND)}, guide_vehicle{true};
std::atomic<Context> current{Context::Menu};
struct Snapshot { uint16_t buttons = 0, pressed = 0; float x = 0, y = 0, look_x = 0, look_y = 0; };
constexpr size_t context_count=size_t(Context::Menu);
std::array<Snapshot, context_count> inputs;
std::mutex mutex;
gpr addr(uint32_t p) { return int32_t(p); }
#if BH_WITH_FRONTEND
using namespace recompinput;
enum class Kind { Button, X, Y, LookX, LookY };
struct Action { GameInput id; Context category; const char* label; const char* description; Kind kind; int value; InputField keyboard, controller; };
InputField key(SDL_Scancode k) { return InputField::keyboard(k); }
InputField pad(SDL_GameControllerButton b) { return InputField::controller_digital(b); }
InputField axis(SDL_GameControllerAxis a, bool positive) { return InputField::controller_analog(a,positive); }
InputField mouse(int b) { return {InputType::Mouse,b}; }
InputField none() { return {}; }
const Action bindings[] = {
#define BH_ACTION(id, group, label, description, kind, value, kb, cont) {GameInput::BH_##id, Context::group, label, description, Kind::kind, value, kb, cont},
#include "bh/action_bindings.inc"
#undef BH_ACTION
};
float value(int profile, GameInput id, uint32_t mouse_buttons) {
    if (profile < 0) return 0;
    float result = 0;
    for (size_t i = 0; i < num_bindings_per_input; ++i) {
        const auto& field = profiles::get_input_binding(profile,id,i);
        if (field.input_type == InputType::Mouse) {
            if (field.input_id > 0 && field.input_id <= 5 && (mouse_buttons & SDL_BUTTON(field.input_id))) result = 1;
        } else result = std::max(result,get_input_analog(0,field));
    }
    return result;
}
#endif
}

bool enabled() {
    static const bool off = [] { const char* v = std::getenv("BH_NO_ACTION_CONTROLS"); return v && *v && *v != '0'; }();
    return use_actions.load() && !off;
}
void set_enabled(bool v) { use_actions = v; }
void set_vehicle_steering(bool v) { guide_vehicle = v; }
bool vehicle_steering() { return enabled() && guide_vehicle.load(); }
Context context() { return current.load(); }

Context classify(uint8_t* rdram, unsigned type) {
    if (!type || type >= 20) return Context::Foot;
    if (type == 19) return Context::Alpha;
    const uint32_t flags = MEM_W(0x4C,addr(0x80257A00 + type*0x70));
    if (flags & 0x100000) return Context::Helicopter; // native vertical-lift controls
    if (flags & 0x20000000) return Context::Aircraft;
    if ((flags & 0x10000000) && !(flags & 0x20)) return Context::Boat;
    return Context::Ground;
}

void update_context(uint8_t* rdram, size_t overlay) {
    const uint32_t player = MEM_W(0,addr(0x80052B34));
    const bool gameplay = ((overlay == 1 && MEM_W(0,addr(0x80052ADC)) == 1) ||
                           (overlay == 2 && (MEM_W(0,addr(0x80052ADC)) == 6 || MEM_W(0,addr(0x80052ADC)) == 9))) &&
        MEM_W(0,addr(0x80048188)) == 0 && player >= 0x80000400 && player < 0x803FFF00;
    const auto next = !gameplay || daisy::modal_open() ? Context::Menu : overlay == 2 ? Context::Indoor : classify(rdram,MEM_BU(0x1A,addr(player)));
    if (next != current.exchange(next)) {
        std::lock_guard lock(mutex);
        for (auto& input : inputs) input = {};
    }
}

void configure_defaults() {
#if BH_WITH_FRONTEND
    for (const auto& a : bindings) {
        set_default_mapping_for_keyboard(a.id,{a.keyboard});
        set_default_mapping_for_controller(a.id,{a.controller});
        set_game_input_name(a.id,a.label);
        set_game_input_description(a.id,a.description);
    }
#endif
}

void poll(bool blocked, uint32_t mouse_buttons) {
    std::array<Snapshot,context_count> next{};
#if BH_WITH_FRONTEND
    if (!blocked && enabled()) {
        const int keyboard = profiles::get_sp_keyboard_profile_index();
        const int controller = profiles::get_sp_controller_profile_index();
        std::array<Snapshot,context_count> kb{}, cont{};
        for (const auto& a : bindings) {
            auto apply = [&](Snapshot& s,float v) {
                switch (a.kind) {
                case Kind::Button: if (v >= 0.5f) s.buttons |= a.value; break;
                case Kind::X: s.x += v*a.value; break;
                case Kind::Y: s.y += v*a.value; break;
                case Kind::LookX: s.look_x += v*a.value; break;
                case Kind::LookY: s.look_y += v*a.value; break;
                }
            };
            apply(kb[size_t(a.category)],value(keyboard,a.id,mouse_buttons));
            apply(cont[size_t(a.category)],value(controller,a.id,0));
        }
        for (size_t i=0;i<next.size();++i) {
            auto& c=cont[i]; auto& k=kb[i]; auto& n=next[i];
            apply_joystick_deadzone(c.x,c.y,&c.x,&c.y);
            apply_joystick_deadzone(c.look_x,c.look_y,&c.look_x,&c.look_y);
            n.buttons = c.buttons | k.buttons;
            n.x = std::clamp(c.x+k.x,-1.0f,1.0f);
            n.y = std::clamp(c.y+k.y,-1.0f,1.0f);
            n.look_x = std::clamp(c.look_x+k.look_x,-1.0f,1.0f);
            n.look_y = std::clamp(c.look_y+k.look_y,-1.0f,1.0f);
        }
    }
#endif
    std::lock_guard lock(mutex);
    for (size_t i=0;i<next.size();++i) {
        if (!blocked) next[i].pressed = inputs[i].pressed | (next[i].buttons & ~inputs[i].buttons);
        inputs[i] = next[i];
    }
}

bool get_input(uint16_t* buttons, float* x, float* y) {
    const auto c = context();
    if (!enabled() || c == Context::Menu) return false;
    std::lock_guard lock(mutex);
    const auto& input = inputs[size_t(c)];
    *buttons = input.buttons | input.pressed; *x = input.x; *y = input.y;
    return true;
}
LookInput consume_frame() {
    std::lock_guard lock(mutex);
    const auto c = context();
    LookInput result;
    if (enabled() && c != Context::Menu) {
        const auto& s = inputs[size_t(c)];
        result = {s.look_x,s.look_y,s.x != 0 || s.y != 0};
    }
    for (auto& s : inputs) s.pressed = 0;
    return result;
}
}
