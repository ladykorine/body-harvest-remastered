// Native input hooks for the USA revision. No game code is replaced: the
// original movement, collision, targeting and camera routines still run.
#include "bh/modern_controls.h"
#include "bh/daisy.h"
#include "bh/starting_weapons.h"
#include "bh/indoor_controls.h"
#include "bh/cheats.h"
#include "bh/mouse_aim.h"
#include "bh/aim_walk_animation.h"
#include "bh/action_controls.h"

#include <atomic>
#include <bit>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <mutex>

#include "recomp.h"
#include <librecomp/overlays.hpp>
#if BH_WITH_FRONTEND
#include <recompinput/profiles.h>
#endif

extern "C" {
extern void (*RT64_PortInspectorVisibilityHook)(bool);
void func_80003064_3C64(uint8_t*, recomp_context*);
void func_800EC484_FB434(uint8_t*, recomp_context*);
void func_800EF14C_FE0FC(uint8_t*, recomp_context*);
void func_800FB504_10A4B4(uint8_t*, recomp_context*);
void func_80107EBC_116E6C(uint8_t*, recomp_context*);
void func_80134D44_143CF4(uint8_t*, recomp_context*);
void func_800EB0C8_FA078(uint8_t*, recomp_context*);
void func_801052E8_114298(uint8_t*, recomp_context*);
void func_801081F0_1171A0(uint8_t*, recomp_context*);
void func_80103E54_112E04(uint8_t*, recomp_context*);
void func_801047C8_113778(uint8_t*, recomp_context*);
void func_80104E00_113DB0(uint8_t*, recomp_context*);
void func_800A2A88_B1A38(uint8_t*, recomp_context*);
}

namespace bh::modern_controls {
namespace {
constexpr uint16_t kFire = 0x2000, kAim = 0x0010;
constexpr uint32_t kPad = 0x80047588, kPlayer = 0x80052B34;
constexpr uint32_t kCamera = 0x80160080, kPitch = 0x80159318;
constexpr uint32_t kMoveBasis = 0x80157A40;
constexpr uint32_t kPlayerAnimation = 0x80157A0C;
// Native low-stick walking averaged 2.175 units/tick in Greece; use a steady
// walking pace while gun poses own the animation instead of locomotion.
constexpr float kAimWalkSpeed = 2.65f;
constexpr float kBackpedalScale = 0.75f;

gpr address(uint32_t a) { return static_cast<int32_t>(a); }
bool valid_pointer(gpr p) {
    const auto a = static_cast<uint32_t>(p);
    return a >= 0x80000400 && a < 0x803FFF00 && (a & 3) == 0;
}
bool forced_off() {
    static const bool off = [] {
        const char* v = std::getenv("BH_NO_MODERN_CONTROLS");
        return v && *v && *v != '0';
    }();
    return off;
}

bool move_shoot_forced_off() {
    static const bool off = [] {
        const char* v = std::getenv("BH_NO_MOVE_SHOOT");
        return v && *v && *v != '0';
    }();
    return off;
}

std::atomic_bool enabled{true}, invert_y{false}, snappy{true}, move_shoot{true};
std::atomic<double> sensitivity{100.0};
std::atomic_bool available{false}, captured{false}, mouse_owner{true}, released{false};
std::atomic_bool inspector_open{false};
std::atomic_size_t gameplay_overlay{0};
SDL_Window* window = nullptr;
bool previous_capture = false;
uint32_t suppress_buttons = 0;
std::mutex input_mutex;
struct Input {
    double dx = 0, dy = 0;
    uint16_t held = 0, pressed = 0;
    bool keyboard_move = false;
} pending;

// These belong to the emulated frame: input is sampled on the scheduler
// thread before it wakes the game thread, which uses it and replies before
// the next sample. SDL never accesses this state.
Input frame;
std::atomic<float> test_dx{0},test_dy{0};
std::atomic<uint64_t> test_until{0};
bool test_active=false;
MouseAim look;
bool looking = false, look_initialized = false, frame_active = false;
bool frame_backpedal = false;
gpr last_player = 0;
struct AimWalk {
    gpr player = 0;
    float x = 0, z = 0;
} aim_walk;

bool trace_enabled() {
    static const bool trace = std::getenv("BH_MOUSE_TRACE") != nullptr;
    return trace;
}

int SDLCALL watch_event(void*, SDL_Event* event) {
    if (event->type == SDL_KEYDOWN && !event->key.repeat) {
        if (event->key.keysym.scancode == SDL_SCANCODE_F2) released = !released.load();
        mouse_owner = true;
    } else if (event->type == SDL_MOUSEMOTION || event->type == SDL_MOUSEBUTTONDOWN) {
        mouse_owner = true;
    } else if (event->type == SDL_CONTROLLERBUTTONDOWN ||
               (event->type == SDL_CONTROLLERAXISMOTION && std::abs(int(event->caxis.value)) > 16000)) {
        mouse_owner = false;
    }
    if (event->type == SDL_MOUSEBUTTONDOWN && captured.load() && !actions::enabled()) {
        const uint16_t bits = event->button.button == SDL_BUTTON_LEFT ? kFire | kAim :
                              event->button.button == SDL_BUTTON_RIGHT ? kAim : 0;
        std::lock_guard lock(input_mutex);
        pending.pressed |= bits;
    }
    return 1;
}

bool keyboard_moving() {
#if BH_WITH_FRONTEND
    using namespace recompinput;
    const int profile = profiles::get_sp_keyboard_profile_index();
    if (profile < 0) return false;
    for (auto axis : {GameInput::X_AXIS_NEG, GameInput::X_AXIS_POS, GameInput::Y_AXIS_NEG, GameInput::Y_AXIS_POS}) {
        for (size_t i = 0; i < num_bindings_per_input; ++i) {
            if (get_input_digital(0, profiles::get_input_binding(profile, axis, i))) return true;
        }
    }
    return false;
#else
    const auto* keys = SDL_GetKeyboardState(nullptr);
    return keys[SDL_SCANCODE_W] || keys[SDL_SCANCODE_A] || keys[SDL_SCANCODE_S] || keys[SDL_SCANCODE_D] ||
           keys[SDL_SCANCODE_UP] || keys[SDL_SCANCODE_LEFT] || keys[SDL_SCANCODE_DOWN] || keys[SDL_SCANCODE_RIGHT];
#endif
}

bool playable(uint8_t* rdram) {
    if (gameplay_overlay.load() != 1 || MEM_W(0, address(0x80052ADC)) != 1 ||
        MEM_W(0, address(0x80048188)) != 0 || MEM_H(0, address(0x80157590)) != 0) return false;
    const gpr player = MEM_W(0, address(kPlayer));
    return valid_pointer(player);
}

void sample_frame(uint8_t* rdram, recomp_context* ctx) {
    aim_walk = {};
    frame_backpedal = false;
    actions::update_context(rdram,gameplay_overlay.load());
    func_80003064_3C64(rdram, ctx);
    cheats::frame(rdram,ctx);
    daisy::frame(rdram,ctx);
    const bool ready = !forced_off() && enabled.load() && (playable(rdram) || indoor::available(rdram));
    available = ready;
    test_active=SDL_GetTicks64()<test_until.load();
    frame_active = ready && (test_active || (captured.load() && mouse_owner.load()) ||
                            (actions::enabled() && !mouse_owner.load()));
    {
        std::lock_guard lock(input_mutex);
        frame = pending;
        pending.dx = pending.dy = 0;
        pending.pressed = 0;
    }
    if(test_active) {frame.dx+=test_dx.load();frame.dy+=test_dy.load();}
    const auto action_look = actions::consume_frame();
    if (actions::enabled()) frame.keyboard_move = action_look.moving;
    if (trace_enabled()) {
        static bool was_ready = false, was_active = false, was_moving = false;
        if (ready != was_ready || frame_active != was_active || frame.keyboard_move != was_moving || frame.dx || frame.dy || frame.pressed) {
            std::fprintf(stderr, "[bh-mouse] ready=%d active=%d delta=%.0f,%.0f buttons=%04x keyboard=%d\n",
                         ready, frame_active, frame.dx, frame.dy, frame.held | frame.pressed, frame.keyboard_move);
        }
        was_ready = ready;
        was_active = frame_active;
        was_moving = frame.keyboard_move;
    }
    indoor::sample(rdram, frame_active, frame.dx, frame.dy, action_look.x, action_look.y, sensitivity.load(), invert_y.load());
    if (gameplay_overlay.load() == 2) {
        frame_active = false; looking = false; look_initialized = false; return;
    }
    if (!frame_active) {
        aim_walk_animation::reset();
        looking = false;
        look_initialized = false;
        frame = {};
        return;
    }
    const gpr player = MEM_W(0, address(kPlayer));
    const bool on_foot = MEM_BU(0x1A, player) == 0;
    if (!look_initialized || player != last_player || looking != on_foot) {
        look.yaw = static_cast<int16_t>(0x4000 - MEM_H(0x48, address(kCamera)));
        look.pitch = -MEM_H(0x4A, address(kCamera));
    }
    last_player = player;
    looking = on_foot;
    look_initialized = true;
    look.move(frame.dx, frame.dy, sensitivity.load(), invert_y.load());
    // Right-stick look is sampled once per 20 Hz simulation tick. Mouse motion
    // keeps its independent linear sensitivity and fractional accumulation.
    if (actions::enabled()) look.move(action_look.x*35,action_look.y*26,100,invert_y.load());
}

bool control_active() {
    return frame_active && (test_active || captured.load() || (actions::enabled() && !mouse_owner.load()));
}

bool foot_controlled(uint8_t* rdram, gpr player) {
    return control_active() && looking && playable(rdram) &&
           player == MEM_W(0, address(kPlayer)) && MEM_BU(0x1A, player) == 0 &&
           (MEM_W(0, address(0x80157A28)) & (0x2 | 0x4 | 0x10 | 0x20 | 0x200 | 0x2000)) == 0;
}

bool locomotion_animation(uint8_t* rdram) {
    // Walking/running and the two idle states. Rolls, jumps, interactions and
    // reactions keep their native facing and animation-driven movement.
    const int animation = MEM_W(0, address(kPlayerAnimation));
    return animation == 0 || animation == 1 || animation == 0x23 || animation == 0x24;
}

bool gun_animation(uint8_t* rdram) {
    // Native aim/fire poses only. Drawing a weapon, planting bombs, throwing
    // grenades and root-motion actions must finish without added movement.
    const int animation = MEM_W(0, address(kPlayerAnimation));
    if (animation < 60 || animation > 84) return false;
    const uint32_t flags = MEM_W(4, address(0x8013E5AC + animation * 0x34));
    return (flags & 0x480) != 0 && (flags & (0x40 | 0x800 | 0x2000)) == 0;
}

void player_update(uint8_t* rdram, recomp_context* ctx) {
    aim_walk = {};
    const gpr player = ctx->r4, pad = ctx->r5;
    if(cheats::noclip_player(rdram,player)) return;
    if (!foot_controlled(rdram, player) || !valid_pointer(pad)) {
        aim_walk_animation::reset();
        starting_weapons::player_update(rdram, ctx);
        return;
    }
    const int8_t sx = MEM_B(2, pad), sy = MEM_B(3, pad);
    const uint16_t buttons = MEM_HU(0, pad);
    const bool aiming = (buttons & kAim) != 0;
    const int16_t resting_facing = MEM_H(0x6,player);
    const bool armed_walk = move_shoot.load() && !move_shoot_forced_off() &&
                            frame.keyboard_move && (buttons & (kAim | kFire)) &&
                            !(buttons & 0x20);
    // The native camera writes its follow heading AFTER sample_frame. Set the
    // movement basis here, where the player routine actually consumes it.
    const int16_t old_basis = MEM_H(0, address(kMoveBasis));
    MEM_H(0, address(kMoveBasis)) = static_cast<int16_t>(0xC000 - look.heading());
    const bool strafe = snappy.load() && locomotion_animation(rdram) &&
                        !(buttons & (kAim | kFire | 0x20)) &&
                        (frame.keyboard_move || (!sx && !sy));
    if (aiming || (armed_walk && (locomotion_animation(rdram) || gun_animation(rdram)))) {
        // WASD must not also turn the gun through the original stick curve.
        MEM_B(2, pad) = MEM_B(3, pad) = 0;
        MEM_H(0xE, player) = look.heading();
        MEM_H(0x6, player) = look.heading();
    } else if (strafe) {
        // +E drives travel (including root motion); +6 is the model's facing.
        // Give the native routine the desired travel heading so it does not
        // start a turn animation, then restore camera-facing orientation below.
        if (sx || sy) {
            const double turn = std::atan2(double(sx), double(sy));
            const int32_t offset = static_cast<int32_t>(std::lround(turn * (65536.0 / (2.0 * 3.141592653589793))));
            MEM_H(0xE, player) = static_cast<int16_t>(look.heading() + offset);
        }
        // With no keys, a running animation can still decelerate. Keep its last
        // travel heading until idle so releasing strafe does not drift forward.
    }
    starting_weapons::player_update(rdram, ctx);
    if (strafe && foot_controlled(rdram, player) && locomotion_animation(rdram)) {
        MEM_H(0x6, player) = (sx || sy) ? look.heading() : resting_facing;
        frame_backpedal = sy < 0;
    }
    MEM_B(2, pad) = sx;
    MEM_B(3, pad) = sy;
    if (armed_walk && foot_controlled(rdram, player) && gun_animation(rdram) &&
        !(MEM_HU(0x20, player) & 0x2) && (sx || sy)) {
        // Keep the gun facing the view. Supply a separate horizontal walking
        // vector to physics, with identical speed for cardinal and diagonal keys.
        const double scale = kAimWalkSpeed / std::hypot(double(sx), double(sy));
        const double yaw = look.heading() * (2.0 * 3.141592653589793 / 65536.0);
        aim_walk = {player,
            static_cast<float>((sy * std::cos(yaw) - sx * std::sin(yaw)) * scale),
            static_cast<float>((sy * std::sin(yaw) + sx * std::cos(yaw)) * scale)};
    }
    const bool pose_allowed = move_shoot.load() && !move_shoot_forced_off() &&
                              foot_controlled(rdram, player) && gun_animation(rdram) &&
                              (buttons & (kAim | kFire)) && !(MEM_HU(0x20, player) & 0x2);
    aim_walk_animation::update(rdram, ctx, static_cast<int32_t>(player),
                               aim_walk.player == player, pose_allowed, sx, sy);
    if (trace_enabled() && strafe && (sx || sy || frame.dx || MEM_W(0, address(kPlayerAnimation)) < 2)) {
        std::fprintf(stderr, "[bh-move] stick=%d,%d camera=%d travel=%d facing=%d old_basis=%d pos=%.2f,%.2f anim=%d\n",
                     sx, sy, look.heading(), MEM_H(0xE, player), MEM_H(0x6, player), old_basis,
                     std::bit_cast<float>(MEM_W(0x4C, player)), std::bit_cast<float>(MEM_W(0x54, player)),
                     MEM_W(0, address(kPlayerAnimation)));
    }
}

void player_root_motion(uint8_t* rdram, recomp_context* ctx) {
    if(cheats::noclip_player(rdram,ctx->r4)) return;
    const gpr player = ctx->r4;
    const bool slow = frame_backpedal && foot_controlled(rdram,player) && locomotion_animation(rdram);
    const float x = std::bit_cast<float>(MEM_W(0x4C,player));
    const float z = std::bit_cast<float>(MEM_W(0x54,player));
    const bool character_walk=playable(rdram) && player==MEM_W(0,address(kPlayer)) && MEM_BU(0x1A,player)==0 && locomotion_animation(rdram) && !(MEM_W(0,address(0x80157A28))&(0x2|0x4|0x10|0x20|0x200|0x2000));
    func_800EB0C8_FA078(rdram,ctx);
    const float scale=(slow?kBackpedalScale:1.0f)*(character_walk?daisy::movement_scale():1.0f);
    if (scale != 1.0f) {
        const float nx = x+(std::bit_cast<float>(MEM_W(0x4C,player))-x)*scale;
        const float nz = z+(std::bit_cast<float>(MEM_W(0x54,player))-z)*scale;
        MEM_W(0x4C,player)=std::bit_cast<int32_t>(nx); MEM_H(0,player)=int16_t(nx);
        MEM_W(0x54,player)=std::bit_cast<int32_t>(nz); MEM_H(4,player)=int16_t(nz);
    }
}

void player_integration(uint8_t* rdram, recomp_context* ctx) {
    if(cheats::noclip_player(rdram,ctx->r4)) return;
    const gpr player = ctx->r4;
    if (aim_walk.player != player || !move_shoot.load() || !foot_controlled(rdram, player) ||
        !gun_animation(rdram) || (MEM_HU(0x20, player) & 0x2) ||
        !(MEM_HU(0, address(kPad)) & (kAim | kFire))) {
        func_80107EBC_116E6C(rdram, ctx);
        return;
    }
    // The original integrator reads horizontal external velocity but does not
    // modify it. Add walking for this call only, before the game's terrain and
    // object collision passes. Preserve knockback and never accumulate drift.
    const auto vx = MEM_W(0x30, player), vz = MEM_W(0x38, player);
    MEM_W(0x30, player) = std::bit_cast<int32_t>(std::bit_cast<float>(vx) + aim_walk.x*daisy::movement_scale());
    MEM_W(0x38, player) = std::bit_cast<int32_t>(std::bit_cast<float>(vz) + aim_walk.z*daisy::movement_scale());
    func_80107EBC_116E6C(rdram, ctx);
    MEM_W(0x30, player) = vx;
    MEM_W(0x38, player) = vz;
    if (trace_enabled()) {
        std::fprintf(stderr, "[bh-aim-walk] step=%.3f,%.3f facing=%d pos=%.2f,%.2f anim=%d buttons=%04x\n",
                     aim_walk.x, aim_walk.z, MEM_H(0xE, player),
                     std::bit_cast<float>(MEM_W(0x4C, player)), std::bit_cast<float>(MEM_W(0x54, player)),
                     MEM_W(0, address(kPlayerAnimation)), MEM_HU(0, address(kPad)));
    }
}

void player_draw(uint8_t* rdram, recomp_context* ctx) {
    const gpr player = ctx->r4;
    // Adam's animated draw routine reads travel yaw directly, unlike the shared
    // vehicle renderer which reads +6. Substitute facing only for this draw;
    // root motion and collision must still receive the original travel yaw.
    const bool direct = foot_controlled(rdram, player) && snappy.load() && locomotion_animation(rdram) &&
                        !(MEM_HU(0, address(kPad)) & (kAim | kFire | 0x20)) &&
                        (frame.keyboard_move || (!MEM_B(2, address(kPad)) && !MEM_B(3, address(kPad))));
    const int16_t travel = direct ? MEM_H(0xE, player) : 0;
    if (direct) MEM_H(0xE, player) = MEM_H(0x6,player);
    const bool pose_allowed = foot_controlled(rdram, player) && move_shoot.load() &&
                              !move_shoot_forced_off() && gun_animation(rdram) &&
                              !(MEM_HU(0x20, player) & 0x2) &&
                              (MEM_HU(0, address(kPad)) & (kAim | kFire));
    const bool layered = pose_allowed && aim_walk_animation::apply(rdram, static_cast<int32_t>(player));
    daisy::player_draw(rdram, ctx, false);
    if (layered) aim_walk_animation::restore(rdram);
    if (direct) MEM_H(0xE, player) = travel;
}

void targeting_update(uint8_t* rdram, recomp_context* ctx) {
    const gpr player = MEM_W(0, address(kPlayer));
    if (!control_active() || !playable(rdram) ||
        !(MEM_HU(0, address(kPad)) & kAim)) {
        starting_weapons::targeting_update(rdram, ctx);
        return;
    }
    const gpr pad = address(kPad);
    const int8_t sx = MEM_B(2, pad), sy = MEM_B(3, pad);
    const bool on_foot = MEM_BU(0x1A, player) == 0;
    if (on_foot && !foot_controlled(rdram, player)) {
        starting_weapons::targeting_update(rdram, ctx);
        return;
    }
    MEM_B(2, pad) = MEM_B(3, pad) = 0;
    // Seed the native target solver with the mouse angles. Its terrain ray,
    // weapon restrictions, projectile spawn and reticle remain authoritative.
    MEM_H(0, address(kPitch)) = look.elevation();
    if (!on_foot) {
        const gpr vehicle_state = MEM_W(0, address(0x80052B2C));
        if (valid_pointer(vehicle_state)) {
            // Include free-look motion made before Aim was pressed. The native
            // solver still clamps this relative heading to the weapon's arc.
            MEM_H(0x36, vehicle_state) = static_cast<int16_t>(MEM_H(6,player) - look.heading());
        }
    }
    starting_weapons::targeting_update(rdram, ctx);
    if (!on_foot && !(actions::vehicle_steering() &&
        actions::classify(rdram,MEM_BU(0x1A,player)) == actions::Context::Aircraft))
        look.pitch = MEM_H(0, address(kPitch));
    MEM_B(2, pad) = sx;
    MEM_B(3, pad) = sy;
}

void camera_interpolation(uint8_t* rdram, recomp_context* ctx) {
    const gpr camera = ctx->r4;
    const gpr player = MEM_W(0,address(kPlayer));
    const bool direct = camera == address(kCamera) && control_active() && playable(rdram) &&
        MEM_W(0,address(0x8016017C)) == 0 &&
        (MEM_BU(0x1A,player) != 0 || foot_controlled(rdram,player));
    if (direct) {
        MEM_H(0x50, camera) = static_cast<int16_t>(0x4000 - look.heading());
        MEM_H(0x52, camera) = -look.elevation();
    }
    func_80134D44_143CF4(rdram, ctx);
    if (direct) {
        // Remove rotational easing only. The original distance/position
        // interpolation and subsequent camera collision routines still run.
        MEM_H(0x48, camera) = MEM_H(0x50, camera);
        MEM_H(0x4A, camera) = MEM_H(0x52, camera);
        if (trace_enabled() && (frame.dx || frame.dy)) {
            const gpr player = MEM_W(0, address(kPlayer));
            std::fprintf(stderr, "[bh-mouse] yaw=%d pitch=%d camera=%d,%d player=%d weapon_pitch=%d\n",
                         look.heading(), look.elevation(), MEM_H(0x48, camera), MEM_H(0x4A, camera),
                         MEM_H(0x6, player), MEM_H(0, address(kPitch)));
        }
    }
}

void vehicle_input(uint8_t* rdram, recomp_context* ctx) {
    const gpr player = MEM_W(0,address(kPlayer)), pad = ctx->r5;
    if (trace_enabled() && playable(rdram) && MEM_BU(0x1A,player) != 0 && valid_pointer(pad)) {
        static unsigned ticks=0;
        if (++ticks%20==0) std::fprintf(stderr,
            "[bh-vehicle] type=%u context=%u buttons=%04x stick=%d,%d pos=%d,%d,%d yaw=%d pitch=%d flags=%04x fuel=%d speed=%.2f state=%d guide=%d\n",
            MEM_BU(0x1A,player),unsigned(actions::context()),MEM_HU(0,pad),MEM_B(2,pad),MEM_B(3,pad),
            MEM_H(0,player),MEM_H(2,player),MEM_H(4,player),MEM_H(6,player),MEM_H(0xA,player),
            MEM_HU(0x20,player),MEM_H(0x3C,player),std::bit_cast<float>(MEM_W(0x58,player)),
            MEM_W(0,address(0x801591AC)),actions::vehicle_steering());
    }
    const auto category = actions::classify(rdram,MEM_BU(0x1A,player));
    const bool aiming_ground = category == actions::Context::Ground && valid_pointer(pad) &&
        (MEM_HU(0,pad) & kAim);
    const bool guide = !aiming_ground && control_active() && playable(rdram) && actions::vehicle_steering() &&
        MEM_BU(0x1A,player) != 0 && valid_pointer(pad) && valid_pointer(ctx->r4) &&
        MEM_W(0x38,ctx->r4) == player &&
        MEM_W(0,address(0x801591AC)) == 0;
    if (!guide) { func_801052E8_114298(rdram,ctx); return; }
    const int8_t x=MEM_B(2,pad), y=MEM_B(3,pad);
    const int16_t error = int16_t(look.heading()-MEM_H(6,player));
    // Feed a bounded steering request into the original vehicle physics. Never
    // teleport the orientation: different vehicles retain their turning limits.
    if (std::abs(int(x)) < 8) {
        const bool reversing=std::bit_cast<float>(MEM_W(0x58,player)) < -0.5f;
        MEM_B(2,pad)=std::clamp((reversing ? -int(error) : int(error))/100,-70,70);
    }
    if (category == actions::Context::Helicopter && std::abs(int(y)) < 8)
        MEM_B(3,pad)=std::clamp(int(-look.elevation()-MEM_H(0xA,player))/100,-60,60);
    func_801052E8_114298(rdram,ctx);
    MEM_B(2,pad)=x; MEM_B(3,pad)=y;
}

// Fixed-wing pitch reads the global stick in this later integration pass,
// after vehicle_input has returned. Positive stick dives; negative climbs.
void aircraft_physics(uint8_t* rdram, recomp_context* ctx) {
    const gpr player=ctx->r4, pad=address(kPad);
    const int8_t y=MEM_B(3,pad);
    const bool guide=control_active() && playable(rdram) && actions::vehicle_steering() &&
        player==MEM_W(0,address(kPlayer)) &&
        actions::classify(rdram,MEM_BU(0x1A,player))==actions::Context::Aircraft &&
        MEM_W(0,address(0x801591AC))==0 && MEM_H(0,address(0x8015930E))==0 &&
        MEM_W(0,address(0x80159268))==0 && std::abs(int(y))<8;
    if(guide) MEM_B(3,pad)=std::clamp(int(-look.elevation()-MEM_H(0xA,player))/100,-60,60);
    func_801081F0_1171A0(rdram,ctx);
    if(guide) MEM_B(3,pad)=y;
}

// The gun solver sets a shared aim flag which the vehicle physics interprets
// as "stick belongs to the gun". Modern look has its own input, so let only
// the driving routines see the normal steering state. Targeting, firing and
// camera code still see Aim, including the native limits on the weapon's arc.
template<recomp_func_t* original>
void vehicle_motion(uint8_t* rdram, recomp_context* ctx) {
    const gpr vehicle = ctx->r4, pad = ctx->r5;
    if (!control_active() || !playable(rdram) || pad != address(kPad) ||
        vehicle != MEM_W(0,address(kPlayer)) || MEM_BU(0x1A,vehicle) == 0 ||
        MEM_W(0,address(0x801591AC)) != 0) {
        original(rdram,ctx);
        return;
    }
    constexpr uint32_t aim_flag = 0x40000;
    const gpr flags = address(0x80159320);
    const uint32_t saved_aim = MEM_W(0,flags) & aim_flag;
    const uint16_t buttons = MEM_HU(0,pad);
    MEM_W(0,flags) &= ~aim_flag;
    MEM_H(0,pad) = buttons & ~kAim;
    original(rdram,ctx);
    MEM_H(0,pad) = buttons;
    // The native acceleration pass can change unrelated driving flags.
    MEM_W(0,flags) = (MEM_W(0,flags) & ~aim_flag) | saved_aim;
}

void reticle_visible(uint8_t* rdram, recomp_context* ctx) {
    func_800A2A88_B1A38(rdram,ctx);
    const bool free_look = control_active() && playable(rdram) &&
        MEM_BU(0x1A,MEM_W(0,address(kPlayer))) != 0 &&
        !(MEM_HU(0,address(kPad)) & (kAim | kFire));
    // Both the primary and ghost reticle consult this native draw predicate.
    // Leave the target solver running even when its marker is hidden.
    if (free_look) ctx->r2 = 0;
}
}  // namespace

void test_look(float dx,float dy,unsigned milliseconds) {
    if(!std::getenv("BH_DEBUG_COMMANDS") || !std::isfinite(dx) || !std::isfinite(dy)) return;
    test_dx=std::clamp(dx,-100.0f,100.0f);test_dy=std::clamp(dy,-100.0f,100.0f);
    test_until=SDL_GetTicks64()+std::min(milliseconds,30000u);
}

void set_enabled(bool value) { enabled = value; }
void set_sensitivity(double value) { if (std::isfinite(value)) sensitivity = std::clamp(value, 0.0, 300.0); }
void set_invert_y(bool value) { invert_y = value; }
void set_snappy_movement(bool value) { snappy = value; }
void set_move_and_shoot(bool value) { move_shoot = value; }

void init(SDL_Window* value) {
    window = value;
    SDL_SetHint(SDL_HINT_MOUSE_RELATIVE_MODE_WARP, "0");
    SDL_AddEventWatch(watch_event, nullptr);
    RT64_PortInspectorVisibilityHook = [](bool open) { inspector_open = open; };
}

void poll(bool menu_open) {
    if (!window) return;
    const bool focused = (SDL_GetWindowFlags(window) & SDL_WINDOW_INPUT_FOCUS) != 0;
    bool capture = !forced_off() && enabled.load() && sensitivity.load() > 0 &&
                   available.load() && focused && !menu_open && !inspector_open.load() &&
                   !released.load() && mouse_owner.load();
    if (capture != previous_capture) {
        if (SDL_SetRelativeMouseMode(capture ? SDL_TRUE : SDL_FALSE) != 0) {
            std::fprintf(stderr, "[bh] relative mouse mode failed: %s\n", SDL_GetError());
            capture = false;
        }
        SDL_GetRelativeMouseState(nullptr, nullptr); // discard warp / menu motion
        if (!capture) SDL_ShowCursor(SDL_ENABLE);
        suppress_buttons = SDL_GetMouseState(nullptr, nullptr);
        std::lock_guard lock(input_mutex);
        pending = {};
    }
    captured = capture;
    previous_capture = capture;
    if (capture) SDL_ShowCursor(SDL_DISABLE);
    int dx = 0, dy = 0;
    uint32_t buttons = SDL_GetRelativeMouseState(&dx, &dy);
    suppress_buttons &= buttons;
    buttons &= ~suppress_buttons;
    actions::poll(menu_open || inspector_open.load() || !focused, capture ? buttons : 0);
    cheats::poll(menu_open || inspector_open.load() || !focused);
    std::lock_guard lock(input_mutex);
    if (!capture) {
        pending = {};
        return;
    }
    pending.dx += dx;
    pending.dy += dy;
    pending.held = (buttons & SDL_BUTTON_LMASK ? kFire | kAim : 0) |
                   (buttons & SDL_BUTTON_RMASK ? kAim : 0);
    pending.keyboard_move = keyboard_moving();
}

uint16_t mouse_buttons() {
    if (actions::enabled()) return 0;
    if (!captured.load()) return 0;
    std::lock_guard lock(input_mutex);
    return pending.held | pending.pressed;
}

void state_restored() {
    indoor::state_restored();
    look_initialized=false;looking=false;aim_walk={};frame_backpedal=false;aim_walk_animation::reset();
    std::lock_guard lock(input_mutex);pending={};frame={};
}

void shutdown() {
    captured = false;
    SDL_DelEventWatch(watch_event, nullptr);
    RT64_PortInspectorVisibilityHook = nullptr;
    SDL_SetRelativeMouseMode(SDL_FALSE);
    window = nullptr;
}

void install() {
    recomp::overlays::add_loaded_function(static_cast<int32_t>(0x80003064), sample_frame);
}

void overlay_loaded(size_t id) {
    indoor::overlay_loaded(id);
    if (id < 3) {
        gameplay_overlay = id;
        available = false;
        looking = false;
        look_initialized = false;
        frame_active = false;
        last_player = 0;
        aim_walk = {};
        aim_walk_animation::reset();
    }
    if (id != 1) return;
    // Flight bypasses are independent of optional modern aim/movement.
    recomp::overlays::add_loaded_function(static_cast<int32_t>(0x800EC484), player_update);
    recomp::overlays::add_loaded_function(static_cast<int32_t>(0x800EB0C8), player_root_motion);
    recomp::overlays::add_loaded_function(static_cast<int32_t>(0x80107EBC), player_integration);
    recomp::overlays::add_loaded_function(static_cast<int32_t>(0x800EF14C), player_draw);
    recomp::overlays::add_loaded_function(static_cast<int32_t>(0x800FB504), targeting_update);
    if(forced_off()) return;
    recomp::overlays::add_loaded_function(static_cast<int32_t>(0x80134D44), camera_interpolation);
    recomp::overlays::add_loaded_function(static_cast<int32_t>(0x801052E8), vehicle_input);
    recomp::overlays::add_loaded_function(static_cast<int32_t>(0x801081F0), aircraft_physics);
    recomp::overlays::add_loaded_function(static_cast<int32_t>(0x80103E54), vehicle_motion<func_80103E54_112E04>);
    recomp::overlays::add_loaded_function(static_cast<int32_t>(0x801047C8), vehicle_motion<func_801047C8_113778>);
    recomp::overlays::add_loaded_function(static_cast<int32_t>(0x80104E00), vehicle_motion<func_80104E00_113DB0>);
    recomp::overlays::add_loaded_function(static_cast<int32_t>(0x800A2A88), reticle_visible);
}
}  // namespace bh::modern_controls
