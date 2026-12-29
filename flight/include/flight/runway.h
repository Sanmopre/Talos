#pragma once

#include "flight/math.h"

#include <string>
#include <vector>

namespace flight {

// A runway in the direction in which it is used. Heights are above sea level, as everywhere here.
struct Runway {
    std::string airport, name; // "LEZL", "27"
    GeoPoint start, end;       // the middle of both ends, on the ground
    double width = 45;         // m
    double displaced = 0;      // m from the start to where landing aircraft may touch down
    bool paved = true;
    std::vector<double> profile; // m, heights evenly spaced from start to end, or empty if it is a plain slope

    std::string label() const { return airport + " " + name; }
    double length() const;
    double heading() const;    // rad
    double height(double along) const;
    // The point there on the ground.
    GeoPoint at(double along) const;
    // Metres along it from its start, to its right, and above it.
    Vec3 local(const GeoPoint& point) const;
    // Whether this is over the runway or its edges.
    bool holds(const Vec3& local) const;
    // Whether an aircraft could use it at all.
    bool plausible() const;
};

} // namespace flight
