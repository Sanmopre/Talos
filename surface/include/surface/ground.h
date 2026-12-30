#pragma once

#include "flight/math.h"

#include <array>
#include <cstdint>
#include <map>
#include <optional>
#include <unordered_map>
#include <vector>

namespace surface {

using flight::GeoPoint;
using flight::Vec3;

enum class Soil { unknown, paved, firm, soft, water };

struct GroundQuestion {
    std::uint64_t id = 0;
    GeoPoint at;
};

// The ground right under the wheels, and the level of the sea. Aircraft are content with squares of 62 m, but a vehicle would float over
// each dip, so this has the corners of squares of 4 m. They come from outside, one by one, and only where somebody is about to go.
class Ground {
public:
    static constexpr double kSquare = 4; // m

    // The height between the corners that are known, or nothing.
    std::optional<double> height(const GeoPoint& at) const;
    Soil soil(const GeoPoint& at) const;
    // The level of the water, as it is known at the nearest place within 100 km.
    std::optional<double> sea(const GeoPoint& at) const;

    // Somebody is here in `seconds`.
    void need(const GeoPoint& at, double seconds);
    // At most so many open questions, the most urgent first. Without an answer they come again.
    std::vector<GroundQuestion> ask(std::size_t most);
    void learn(std::uint64_t id, std::optional<double> height, Soil soil);

    void advance(double seconds);

private:
    struct Spot {
        std::optional<double> height;
        Soil soil = Soil::unknown;
        double asked = -1e9, answered = -1e9; // s
    };
    struct Water { GeoPoint at; double level = 0; };

    static std::array<std::uint64_t, 4> corners(const GeoPoint& at, double& north, double& east);
    static GeoPoint place(std::uint64_t id);

    std::unordered_map<std::uint64_t, Spot> spots_;
    std::map<std::uint64_t, double> wishes_; // urgency
    std::map<std::uint64_t, Water> waters_;  // one for each tenth of a degree
    double time_ = 0;
};

} // namespace surface
