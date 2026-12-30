#pragma once

#include "flight/math.h"

#include <cstdint>
#include <string>
#include <vector>

namespace surface {

using flight::GeoPoint;

// Where the land is, from a file with the coasts of the world. They are good to some hundred metres, so this keeps ships off the beach, but
// not off a pier.
class Coast {
public:
    // Reads a file of tools/coast.js, or throws.
    void load(const std::string& path);
    bool empty() const { return cells_.empty(); }

    bool land(const GeoPoint& at) const;
    // Metres to the nearest coast, or `most` if it is farther.
    double away(const GeoPoint& at, double most = 20000) const;
    // Whether the straight way from here to there meets land. How far it is until then goes to `until`, m.
    bool blocked(const GeoPoint& from, const GeoPoint& to, double* until = nullptr) const;
    // Whether a ship can be here. Harbours lie closer to the land than the coasts of the file are good for, so it may be a little inland.
    bool navigable(const GeoPoint& at) const { return cells_.empty() || !land(at) || away(at, 1500) < 1200; }

private:
    struct Edge { float x1, y1, x2, y2; }; // degrees
    struct Cell { std::uint32_t first = 0, count = 0; bool land = false; }; // land: at its middle

    const Cell& cell(int row, int column) const;

    std::vector<Cell> cells_;
    std::vector<std::uint32_t> list_; // the edges in each cell, one cell after the other
    std::vector<Edge> edges_;
};

} // namespace surface
