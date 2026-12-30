#pragma once

#include "flight/math.h"

#include <array>

namespace surface {

using flight::Vec3;

// The wind, and the waves that it makes. The waves are a dozen long-crested ones of different length that run about with the wind, as many
// as it takes for a sea that does not repeat itself.
class Sea {
public:
    // state: 0 to 9 on the scale of Douglas, or -1 for the one that goes with the wind. wind: NED, where the air goes, m/s
    void set(int state, const Vec3& wind);
    const Vec3& wind() const { return wind_; }
    double waveHeight() const { return height_; } // significant, m
    int state() const { return state_; }

    // How the water moves a hull of this size: `x` north and `y` east of a fixed place, m.
    struct Push { double heave = 0, pitch = 0, slope = 0; }; // m, rad with the bow up, and rad of the water across, up on the port side
    Push push(double x, double y, double heading, double length, double beam) const;

    void advance(double seconds) { time_ += seconds; }

private:
    struct Wave { double amplitude = 0, number = 0, pace = 0, north = 1, east = 0, phase = 0; };
    std::array<Wave, 12> waves_ {};
    Vec3 wind_;
    double height_ = 0, time_ = 0;
    int state_ = 0;
};

} // namespace surface
