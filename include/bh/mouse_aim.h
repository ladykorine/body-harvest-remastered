#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>

namespace bh::modern_controls {

// Binary angles match the game: 65536 units = one turn. Keep fractional
// counts between frames so low sensitivities do not introduce a dead zone.
struct MouseAim {
    double yaw = 0.0;
    double pitch = 0.0;

    void move(double dx, double dy, double sensitivity, bool invert_y) {
        if (!std::isfinite(dx) || !std::isfinite(dy) || !std::isfinite(sensitivity)) return;
        const double scale = (0.12 * 65536.0 / 360.0) * std::clamp(sensitivity, 0.0, 300.0) / 100.0;
        yaw = std::remainder(yaw + dx * scale, 65536.0);
        pitch = std::clamp(pitch + dy * scale * (invert_y ? 1.0 : -1.0), -8000.0, 8000.0);
    }

    int16_t heading() const { return static_cast<int16_t>(static_cast<int32_t>(yaw)); }
    int16_t elevation() const { return static_cast<int16_t>(pitch); }
};

}  // namespace bh::modern_controls
