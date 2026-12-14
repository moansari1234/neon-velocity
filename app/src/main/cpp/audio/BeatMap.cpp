#include "audio/BeatMap.hpp"

#include <cmath>
#include <cstdint>

namespace neon {

bool BeatMap::validateSafeLanes(double windowSec) const noexcept {
    if (obstacles.empty()) {
        return true;
    }
    if (windowSec < 0.0 || !std::isfinite(windowSec)) {
        return false;
    }

    constexpr double kEps = 1e-9;
    bool sorted = true;
    double prevTime = -1e30;
    for (const auto& obs : obstacles) {
        if (!std::isfinite(obs.timeSec) || obs.lane < 0 || obs.lane > 2) {
            return false;
        }
        if (obs.timeSec < prevTime) {
            sorted = false;
        }
        prevTime = obs.timeSec;
    }

    if (sorted) {
        std::size_t right = 0;
        std::size_t laneCounts[3] = {0u, 0u, 0u};
        for (std::size_t left = 0; left < obstacles.size(); ++left) {
            const double windowEnd = obstacles[left].timeSec + windowSec + kEps;
            while (right < obstacles.size() && obstacles[right].timeSec <= windowEnd) {
                ++laneCounts[obstacles[right].lane];
                ++right;
            }
            if (laneCounts[0] > 0u && laneCounts[1] > 0u && laneCounts[2] > 0u) {
                return false;
            }
            --laneCounts[obstacles[left].lane];
        }
        return true;
    }

    // Fallback for unsorted fixture inputs (zero heap allocations)
    for (std::size_t i = 0; i < obstacles.size(); ++i) {
        const double tStart = obstacles[i].timeSec;
        const double tEnd = tStart + windowSec + kEps;
        uint32_t laneMask = 0u;
        for (std::size_t j = 0; j < obstacles.size(); ++j) {
            const double tj = obstacles[j].timeSec;
            if (tj >= tStart - kEps && tj <= tEnd) {
                laneMask |= (1u << static_cast<uint32_t>(obstacles[j].lane));
                if (laneMask == 0x7u) {
                    return false;
                }
            }
        }
    }
    return true;
}

}  // namespace neon
