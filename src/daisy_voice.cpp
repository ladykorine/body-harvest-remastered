// US 1.0 sound bank. Reserve an empty instrument slot for Daisy so queued
// voices, including other actors using effect 0x185, keep their own sample.
#include "bh/daisy.h"
#include "librecomp/overlays.hpp"
#include <cstdint>
#include <cstdio>
#include <fstream>
#include <vector>

extern "C" {
void func_80012A74_13674(uint8_t*, recomp_context*);
void func_80000B14_1714(uint8_t*, recomp_context*);
void func_80123AC4_132A74(uint8_t*, recomp_context*);
void func_801371B8_146168(uint8_t*, recomp_context*);
void func_80006DAC_79AC(uint8_t*, recomp_context*);
void func_800153D8_15FD8(uint8_t*, recomp_context*);
}

namespace bh::daisy::voice {
namespace {
constexpr int original = 0x185;
constexpr int scream = 0x172;
// Above aim-walk's private stack. Sample and descriptors live for the session.
constexpr int32_t instrument = int32_t(0x807D4000);
constexpr int32_t sound = instrument + 0x20;
constexpr int32_t wave = sound + 0x10;
constexpr int32_t envelope = wave + 0x18;
constexpr int32_t samples = instrument + 0x80;
constexpr size_t capacity = 0x4000;
std::vector<uint8_t> encoded;
bool ready = false;
thread_local bool player_death = false;
thread_local bool queued = false;

void init_bank(uint8_t* rdram, recomp_context* ctx) {
    ready = false;
    func_80012A74_13674(rdram, ctx);
    const int32_t bank = MEM_W(0, int32_t(0x8006AB8C));
    if (!bank || MEM_H(0, bank) <= original) return;
    // alBnkfNew relocates even a zero instrument offset to the bank-file base.
    const int32_t slot = MEM_W(12 + 4*scream, bank);
    if (slot && slot != MEM_W(0, int32_t(0x8006AB48))) return;
    const int32_t stock = MEM_W(12 + 4*original, bank);
    if (!stock) return;
    const int32_t clip = MEM_W(16, stock);
    const int32_t table = MEM_W(8, clip);
    const int32_t env = MEM_W(0, clip);
    for (int i=0; i<20; i+=4) MEM_W(i, instrument) = MEM_W(i, stock);
    for (int i=0; i<16; i+=4) MEM_W(i, sound) = MEM_W(i, clip);
    for (int i=0; i<20; i+=4) MEM_W(i, wave) = MEM_W(i, table);
    for (int i=0; i<16; i+=4) MEM_W(i, envelope) = MEM_W(i, env);
    MEM_W(16, instrument) = sound;
    MEM_W(0, sound) = envelope;
    MEM_W(8, sound) = wave;
    MEM_W(0, wave) = samples;
    MEM_W(4, wave) = int32_t(encoded.size());
    // The stock envelope duration is expressed at unity pitch (32 kHz).
    MEM_W(4, envelope) = int32_t((encoded.size()/9*16)*1000000ULL/32000);
    for (size_t i=0; i<encoded.size(); ++i) MEM_B(i, samples) = encoded[i];
    for (size_t i=encoded.size(); i<encoded.size()+32; ++i) MEM_B(i, samples) = 0;
    MEM_B(scream, int32_t(0x80032228)) = MEM_BU(original, int32_t(0x80032228));
    MEM_H(2*scream, int32_t(0x80031F04)) = MEM_H(2*original, int32_t(0x80031F04));
    MEM_W(4*scream, int32_t(0x80032430)) = MEM_W(4*original, int32_t(0x80032430));
    MEM_W(4*scream, int32_t(0x80032A78)) = 0x3E800000; // 0.25 pitch, 8 kHz
    MEM_W(12 + 4*scream, bank) = instrument;
    ready = true;
}

void sample_address(uint8_t* rdram, recomp_context* ctx) {
    const uint32_t offset = uint32_t(ctx->r4) - uint32_t(samples);
    if (offset < encoded.size()+32) {
        ctx->r2 = (uint32_t(samples) & 0xFFFFFF) + offset;
        return;
    }
    func_80000B14_1714(rdram, ctx);
}

void actor_death(uint8_t* rdram, recomp_context* ctx) {
    const bool outer = player_death, outer_queued = queued;
    const int32_t actor = int32_t(ctx->r4);
    player_death = ready && selected() && actor && actor == MEM_W(0, int32_t(0x80052B34))
        && MEM_BU(0x1A, actor) == 0;
    queued = false;
    func_80123AC4_132A74(rdram, ctx);
    player_death = outer;
    queued = outer_queued;
}

void positional_sound(uint8_t* rdram, recomp_context* ctx) {
    if (player_death && ctx->r5 == original) {
        if (!MEM_W(0, int32_t(0x80052AD0))) return;
        ctx->r5 = scream;
        queued = true;
    }
    func_801371B8_146168(rdram, ctx);
}

void transition(uint8_t* rdram, recomp_context* ctx) {
    // Submerged, indoor and captured-player deaths can skip the positional cue.
    const int32_t actor = MEM_W(0, int32_t(0x80052B34));
    if (ready && selected() && !queued && ctx->r5 == 0 && MEM_W(0, int32_t(0x80052AD0))
        && actor && MEM_BU(0x1A, actor) == 0 && MEM_H(0x1C, actor) <= 0) {
        auto call = *ctx;
        call.r4 = scream;
        func_800153D8_15FD8(rdram, &call);
    }
    func_80006DAC_79AC(rdram, ctx);
}
}

void install() {
    std::ifstream file("assets/audio/female-scream.vadpcm", std::ios::binary | std::ios::ate);
    const auto length = file.tellg();
    if (length <= 0 || length > capacity || std::streamoff(length)%9 != 0) {
        std::fprintf(stderr, "[bh-daisy] Missing or invalid death voice asset\n");
        return;
    }
    encoded.resize(size_t(length));
    file.seekg(0);
    if (!file.read(reinterpret_cast<char*>(encoded.data()), length)) {
        encoded.clear();
        return;
    }
    // Each 9-byte frame uses one of the stock cue's four predictors.
    for (size_t frame = 0; frame < encoded.size(); frame += 9) {
        if ((encoded[frame] & 15) >= 4 || (encoded[frame] >> 4) > 12) {
            std::fprintf(stderr, "[bh-daisy] Invalid death voice frame\n");
            encoded.clear();
            return;
        }
    }
    recomp::overlays::add_loaded_function(int32_t(0x80012A74), init_bank);
    recomp::overlays::add_loaded_function(int32_t(0x80000B14), sample_address);
    recomp::overlays::add_loaded_function(int32_t(0x80006DAC), transition);
}

void outdoor_loaded() {
    if (encoded.empty()) return;
    recomp::overlays::add_loaded_function(int32_t(0x80123AC4), actor_death);
    recomp::overlays::add_loaded_function(int32_t(0x801371B8), positional_sound);
}
}
