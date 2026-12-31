#pragma once
#include <array>
#include <cstdint>
#include <memory>
#include <span>
#include <vector>
namespace RT64 { struct State; }
namespace bh::models {
using Vec3 = std::array<float,3>;
using Matrix = std::array<float,16>; // Native row-vector matrix layout.
struct Vertex { Vec3 p,n; std::array<float,2> uv; std::array<uint8_t,2> joints; float weight; };
struct Material { uint64_t hash; unsigned size; bool clamp,emissive; };
struct Batch { unsigned first,count,material; };
struct Mesh { std::span<const Vertex> vertices; std::span<const uint16_t> indices; std::span<const Batch> batches; };
enum class Model { DaisyShip, DaisyField, AdamField, AdamShip };
inline constexpr char daisy_pack[]="assets/daisy/hd", adam_pack[]="assets/adam/hd";
struct Frame { Model model=Model::DaisyShip; std::array<Matrix,16> local; Vec3 offset{}; bool model_space=false; };
struct Skinned { Vec3 p,n; };
inline constexpr uint32_t opcode=0x4849;
void set_enabled(bool value);
bool enabled(Model model);
void install();
Matrix multiply(const Matrix& a,const Matrix& b);
const std::array<Vec3,16>& bind(Model model);
const Mesh& mesh(Model model);
std::span<const Material> materials(Model model);
std::vector<Skinned> skin(const Frame& frame);
uint32_t publish(std::shared_ptr<const Frame> frame);
std::shared_ptr<const Frame> consume(uint32_t token);
void render(RT64::State* state,uint32_t token);
}
