// Layer the user's ROM-provided walk over the legs of the native gun pose.
// Animation decoding and terrain-aware footstep sounds remain game routines.
#include "bh/aim_walk_animation.h"

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <vector>

extern "C" {
void func_8000CDFC_D9FC(uint8_t*, recomp_context*);
void func_8000CF4C_DB4C(uint8_t*, recomp_context*);
void func_800EBA54_FAA04(uint8_t*, recomp_context*);
}

namespace bh::aim_walk_animation {
namespace {
constexpr int32_t kPose = static_cast<int32_t>(0x80157600);
constexpr int32_t kClip = static_cast<int32_t>(0x807D0000);
constexpr int32_t kWalkPose = static_cast<int32_t>(0x807D1000);
constexpr int32_t kStack = static_cast<int32_t>(0x807D3FE0);
constexpr float kDistancePerTick = 2.2f;
constexpr float kBlendStep = 0.25f; // 200 ms at the outdoor simulation's 20 Hz

struct Joint {
    std::array<float, 3> angles{}, position{};
};
struct WalkFrame {
    std::array<Joint, 6> legs;
    float height = 0;
    int key = 0;
    float time = 0;
};
std::vector<WalkFrame> cycle;
int32_t owner = 0;
float weight = 0, phase = 0, leg_yaw = 0;
float last_x = 0, last_z = 0;
bool was_walking = false;
std::array<uint32_t, 30> saved_legs;
uint32_t saved_height = 0, saved_chest = 0;

bool disabled() {
    static const bool off = [] {
        const char* v = std::getenv("BH_NO_AIM_WALK_ANIMATION");
        return v && *v && *v != '0';
    }();
    return off;
}
bool trace() { static const bool on = std::getenv("BH_MOUSE_TRACE") != nullptr; return on; }
float read_float(uint8_t* rdram, int32_t base, int offset) {
    return std::bit_cast<float>(MEM_W(offset, base));
}
void write_float(uint8_t* rdram, int32_t base, int offset, float value) {
    MEM_W(offset, base) = std::bit_cast<int32_t>(value);
}
float mix_angle(float from, float to, float amount) {
    // Skeletal angles use 8192 units per turn (the renderer multiplies by 8).
    return from + std::remainder(to - from, 8192.0f) * amount;
}
recomp_context animation_context(const recomp_context* context) {
    recomp_context call = *context;
    call.r29 = kStack;
    return call;
}

bool load_cycle(uint8_t* rdram, const recomp_context* context) {
    auto call = animation_context(context);
    call.r4 = kClip;
    call.r5 = kWalkPose;
    call.r6 = 16;
    call.r7 = MEM_W(0, static_cast<int32_t>(0x8013E5AC)); // walk asset, from this ROM
    MEM_W(0x10, call.r29) = 1; // initialize at the first pose
    func_8000CDFC_D9FC(rdram, &call);
    cycle.clear();
    // Sample the game's decoder into a runtime-only cycle. No animation assets
    // are bundled or written out. A bounded cycle also protects the draw path.
    for (int tick = 0; tick < 128 && MEM_W(0xE50, kClip) != 0; ++tick) {
        WalkFrame sample;
        sample.height = read_float(rdram, kWalkPose, 0xC);
        sample.key = MEM_W(0x18, kWalkPose);
        sample.time = read_float(rdram, kWalkPose, 0x1C);
        for (int joint = 0; joint < 6; ++joint) {
            const int32_t bone = kWalkPose + (joint + 1) * 0x40;
            for (int axis = 0; axis < 3; ++axis) {
                sample.legs[joint].angles[axis] = MEM_H(axis * 2, bone);
                sample.legs[joint].position[axis] = read_float(rdram, bone, 8 + axis * 4);
            }
        }
        cycle.push_back(sample);
        call = animation_context(context);
        call.r4 = kClip; call.r5 = kWalkPose; call.r6 = 16;
        call.r7 = std::bit_cast<int32_t>(1.0f);
        func_8000CF4C_DB4C(rdram, &call);
    }
    if (cycle.size() < 2 || MEM_W(0xE50, kClip) != 0) {
        cycle.clear();
        return false;
    }
    if (trace()) std::fprintf(stderr, "[bh-walk-pose] loaded %zu walk frames\n", cycle.size());
    return true;
}

void foot_contact(uint8_t* rdram, const recomp_context* context, int32_t player, int index) {
    const auto& sample = cycle[index];
    MEM_W(0x18, kWalkPose) = sample.key;
    write_float(rdram, kWalkPose, 0x1C, sample.time);
    auto call = animation_context(context);
    call.r4 = player; call.r5 = 0; call.r6 = kWalkPose;
    func_800EBA54_FAA04(rdram, &call);
    if (trace() && (sample.key == 3 || sample.key == 8) && sample.time == 1.0f) {
        std::fprintf(stderr, "[bh-walk-pose] footstep phase=%d key=%d\n", index, sample.key);
    }
}
} // namespace

void reset() {
    cycle.clear();
    owner = 0;
    weight = phase = leg_yaw = 0;
    was_walking = false;
}

void update(uint8_t* rdram, const recomp_context* context, int32_t player,
            bool walking, bool can_blend, int8_t stick_x, int8_t stick_y) {
    if (disabled() || !can_blend) {
        weight = 0;
        was_walking = false;
        return;
    }
    if (owner != player) {
        weight = phase = leg_yaw = 0;
        was_walking = false;
        owner = player;
    }
    const float x = read_float(rdram, player, 0x4C), z = read_float(rdram, player, 0x54);
    float distance = was_walking ? std::hypot(x - last_x, z - last_z) : 0;
    const bool moving = walking && (!was_walking || distance > 0.05f);
    last_x = x; last_z = z;
    const bool starting = !was_walking;
    was_walking = walking;
    if (walking && cycle.empty() && !load_cycle(rdram, context)) return;
    if (moving) {
        if (weight == 0) phase = 0;
        weight = std::min(1.0f, weight + kBlendStep);
        const bool reverse = stick_y < 0;
        const float sign = reverse ? -1.0f : 1.0f;
        const float target_yaw = std::atan2(sign * stick_x, sign * stick_y) * (8192.0f / (2.0f * 3.14159265358979323846f));
        leg_yaw += std::clamp(target_yaw - leg_yaw, -384.0f, 384.0f);
        float ticks = starting ? 0 : std::clamp(distance / kDistancePerTick, 0.0f, 1.5f);
        if (std::abs(ticks - 1.0f) < 0.02f) ticks = 1;
        const float end = phase + sign * ticks;
        // Emit a contact once when crossing its frame, in either direction.
        // Distance-based progression stops both the gait and sounds at a wall.
        int crossed = reverse ? int(std::ceil(phase)) - 1 : int(std::floor(phase)) + 1;
        while (reverse ? crossed >= std::ceil(end) : crossed <= std::floor(end)) {
            const int index = (crossed % int(cycle.size()) + int(cycle.size())) % int(cycle.size());
            if (weight >= 0.5f) foot_contact(rdram, context, player, index);
            crossed += reverse ? -1 : 1;
        }
        phase = std::fmod(end + cycle.size(), cycle.size());
    } else {
        weight = std::max(0.0f, weight - kBlendStep);
    }
    if (trace() && (walking || weight > 0)) {
        std::fprintf(stderr, "[bh-walk-pose] phase=%.2f weight=%.2f legs=%.0f distance=%.3f\n", phase, weight, leg_yaw, distance);
    }
}

bool apply(uint8_t* rdram, int32_t player) {
    if (disabled() || player != owner || weight <= 0 || cycle.empty()) return false;
    const auto& a = cycle[int(phase)];
    const auto& b = cycle[(int(phase) + 1) % cycle.size()];
    const float fraction = phase - int(phase);
    const float blend = weight * weight * (3 - 2 * weight);
    for (int joint = 0; joint < 6; ++joint) {
        const int32_t bone = kPose + (joint + 1) * 0x40;
        for (int word = 0; word < 5; ++word) saved_legs[joint * 5 + word] = MEM_W(word * 4, bone);
        for (int axis = 0; axis < 3; ++axis) {
            float angle = mix_angle(a.legs[joint].angles[axis], b.legs[joint].angles[axis], fraction);
            if ((joint == 0 || joint == 3) && axis == 1) angle += leg_yaw;
            MEM_H(axis * 2, bone) = static_cast<int16_t>(std::lround(mix_angle(MEM_H(axis * 2, bone), angle, blend)));
            const float target = std::lerp(a.legs[joint].position[axis], b.legs[joint].position[axis], fraction);
            write_float(rdram, bone, 8 + axis * 4, std::lerp(read_float(rdram, bone, 8 + axis * 4), target, blend));
        }
    }
    saved_height = MEM_W(0xC, kPose);
    saved_chest = MEM_W(7 * 0x40 + 0xC, kPose);
    const float height = std::lerp(a.height, b.height, fraction);
    const float lift = (height - std::bit_cast<float>(saved_height)) * blend;
    write_float(rdram, kPose, 0xC, std::bit_cast<float>(saved_height) + lift);
    // The chest is the parent of head/arms/weapon. Counter the pelvis bob here
    // so those parts keep their original world pose while the feet stay planted.
    write_float(rdram, kPose, 7 * 0x40 + 0xC, std::bit_cast<float>(saved_chest) - lift);
    return true;
}

void restore(uint8_t* rdram) {
    for (int joint = 0; joint < 6; ++joint) {
        for (int word = 0; word < 5; ++word) MEM_W(word * 4, kPose + (joint + 1) * 0x40) = saved_legs[joint * 5 + word];
    }
    MEM_W(0xC, kPose) = saved_height;
    MEM_W(7 * 0x40 + 0xC, kPose) = saved_chest;
}
} // namespace bh::aim_walk_animation
