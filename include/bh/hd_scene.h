#pragma once

#include "bh/terrain_join.h"
#include <array>
#include <cstdint>
#include <memory>
#include <vector>

namespace bh::hd {
// All coordinates use cartridge world units. No pointers into RDRAM survive
// publication: the graphics worker owns an immutable snapshot of each frame.
struct Vertex { float x, y, z; uint8_t r, g, b, a = 255; };
struct Cell { uint32_t a, b, c, d; uint16_t material; };
struct Bounds { float min_x, min_y, min_z, max_x, max_y, max_z; };
struct Chunk {
    uint32_t id;
    Bounds bounds;
    std::vector<Vertex> vertices;
    std::vector<uint32_t> indices;
    std::vector<Cell> cells;
};
struct Sample { uint16_t height; std::array<uint8_t, 3> color; uint16_t material = 0; bool operator==(const Sample&) const = default; };
using Samples = std::array<Sample, 256 * 256>;
struct Region { int16_t min_x, min_z, max_x, max_z; };
struct Area { Region main; std::array<Region,2> holes{}; };
enum class BoundaryKind { Outer, Internal };
struct Boundary { float x0, z0, x1, z1; BoundaryKind kind; };
// Adjacent rectangles are unioned before identifying boundaries, so internal
// shield lines never receive the future opaque exterior-fog treatment.
std::vector<Boundary> boundaries(const std::vector<Area>& regions);

class TerrainCache {
    Samples previous_{};
    std::array<std::shared_ptr<const Chunk>, 256> chunks_{};
    bool initialized_ = false;
public:
    size_t update(const Samples& samples);
    const auto& chunks() const { return chunks_; }
    void clear();
};
struct Frame {
    uint64_t generation = 0;
    bool water_pass = false;
    int water_height = 0, ticks = 0;
    std::array<int16_t,9> water_cosine{};
    std::array<float,2> uv_x{0,32}, uv_z{0,32};
    TerrainJoin join;
    std::array<std::shared_ptr<const Chunk>, 256> terrain;
    std::vector<Boundary> area_boundaries;
    int level = 0, stage = 0;
    int center_x = 0, center_z = 0;
};
// A bounded ownership queue. Tokens are unique across level transitions;
// consuming a delayed token cannot accidentally render a newer level.
uint32_t publish(std::shared_ptr<const Frame> frame);
std::shared_ptr<const Frame> consume(uint32_t token);
void clear_pending();
bool enabled();
void set_enabled(bool value);
void reset();
void emit(uint8_t* rdram, uint32_t native_vertices = 0);
void emit_water(uint8_t* rdram, uint32_t native_vertices = 0);
void install_renderer();
} // namespace bh::hd
