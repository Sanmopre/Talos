#pragma once

#include "surface/coast.h"
#include "surface/unit.h"

#include <string>
#include <vector>

namespace surface {

// What the officer of the watch decides: which course to steer so that nobody gets too close, after the rules for preventing collisions at
// sea (COLREGs 13 to 17), and so that the ship stays off the land.
struct Advice {
    double course = 0;    // rad, over the ground
    bool stop = false;    // there is no safe way on
    std::string avoiding; // whom, or "land"
};

// far: how far the ship goes on this course, m. before: what was decided last, so that it does not change its mind all the time.
Advice keepClear(const std::string& name, const Motion& ship, double length, double course, double speed, double far,
                 const std::vector<Other>& others, const Coast& coast, const Advice& before);

} // namespace surface
