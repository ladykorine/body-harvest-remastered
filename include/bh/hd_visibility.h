#pragma once
#include <algorithm>

namespace bh::hd {
// RT64 expands the projection after its CPU display-list pass. Culling must
// include that wider image and a guard band for interpolated camera motion.
inline float horizontal_clip_scale(float aspect, bool expand) {
    return (expand ? std::max(1.0f, aspect / (4.0f/3.0f)) : 1.0f) * 1.20f;
}
inline unsigned clip_mask(float x,float y,float z,float w,float horizontal) {
    return (x < -w*horizontal ? 1U:0U) | (x > w*horizontal ? 2U:0U) |
           (y < -w*1.20f ? 4U:0U) | (y > w*1.20f ? 8U:0U) |
           (z < -w ? 16U:0U) | (z > w ? 32U:0U);
}
} // namespace bh::hd
