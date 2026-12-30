#include "surface/sea.h"

namespace surface {

using flight::kGravity;
using flight::kPi;

namespace {

// Significant wave height by the state of the sea, m: the middle of what the scale of Douglas gives.
constexpr double kHeights[] = {0, 0.05, 0.3, 0.9, 1.9, 3.2, 5, 7.5, 11, 15};

int stateFor(double wind)
{
    int state = 0;
    // The height of a sea that had time to grow (Pierson and Moskowitz).
    while (state < 9 && 0.0246 * wind * wind > 0.5 * (kHeights[state] + kHeights[state + 1])) ++state;
    return state;
}

// How much is left of a wave under a hull that spans so much of it: sin(x) / x.
double averaged(double x) { return std::abs(x) < 1e-3 ? 1 : std::sin(x) / x; }

} // namespace

void Sea::set(int state, const Vec3& wind)
{
    wind_ = wind;
    const double speed = std::hypot(wind.x, wind.y);
    state_ = state < 0 ? stateFor(speed) : std::min(state, 9);
    height_ = kHeights[state_];
    const double period = 4.5 * std::sqrt(std::max(0.05, height_)) + 1.5; // s, at the peak
    const double peak = 2 * kPi / period, towards = speed > 0.5 ? std::atan2(wind.y, wind.x) : 1.2;
    double energy = 0;
    const auto count = static_cast<double>(waves_.size());
    for (std::size_t i = 0; i < waves_.size(); ++i) {
        Wave& w = waves_[i];
        const double n = static_cast<double>(i);
        w.pace = peak * (0.65 + 1.35 * (n + 0.5 * std::sin(7 * n)) / count);
        w.number = w.pace * w.pace / kGravity;
        const double r = peak / w.pace, spectrum = std::pow(r, 5) * std::exp(-1.25 * std::pow(r, 4)); // of Bretschneider
        w.amplitude = std::sqrt(spectrum);
        energy += spectrum / 2;
        const double way = towards + 0.5 * std::sin(2.4 * n + 1);
        w.north = std::cos(way);
        w.east = std::sin(way);
        w.phase = std::fmod(2.39996 * n * n + n, 2 * kPi);
    }
    // The significant height is four times the root of the energy.
    const double scale = height_ / 4 / std::sqrt(energy);
    for (Wave& w : waves_) w.amplitude *= scale;
}

Sea::Push Sea::push(double x, double y, double heading, double length, double beam) const
{
    Push push;
    if (height_ <= 0) return push;
    const double c = std::cos(heading), s = std::sin(heading);
    for (const Wave& w : waves_) {
        const double along = w.number * (w.north * c + w.east * s), across = w.number * (w.east * c - w.north * s);
        const double left = w.amplitude * averaged(along * length / 2) * averaged(across * beam / 2);
        const double phase = w.number * (w.north * x + w.east * y) - w.pace * time_ + w.phase;
        push.heave += left * std::cos(phase);
        // The bow goes up where the water rises ahead.
        push.pitch -= left * along * std::sin(phase);
        push.slope += left * across * std::sin(phase);
    }
    return push;
}

} // namespace surface
