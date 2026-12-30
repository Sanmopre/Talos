#pragma once

#include "flight/math.h"

#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace flight {

// A straight line for somebody outside to look along.
struct Sightline {
    std::uint64_t id = 0;
    GeoPoint from, to;
};

// Who is hidden from whom behind mountains, buildings and trees. That is known outside, one line at a time, and each question costs
// something there. So a line is only asked about while somebody needs it, and one answer serves both ends. The curve of the earth is worked
// out here, so that much is known even if nobody answers.
class Sight {
public:
    // Whether the earth itself is in the way. Light and radar bend a little towards the ground, so they reach further than a straight line.
    static bool beyondHorizon(const GeoPoint& a, const GeoPoint& b);

    // Somebody needs to know whether these two see each other, and again every `period` seconds. To be repeated while it matters.
    void need(const std::string& a, const GeoPoint& atA, const std::string& b, const GeoPoint& atB, double period);
    // As far as is known. True while nobody has answered.
    bool clear(const std::string& a, const std::string& b) const;

    // At most this many of the lines that are due, the ones that are most overdue first. Each has to be answered with learn(), or it is
    // asked about again.
    std::vector<Sightline> ask(std::size_t most);
    // The answer, or nothing if it cannot be told now.
    void learn(std::uint64_t id, std::optional<bool> clear);

    void advance(double seconds);
    std::size_t lines() const { return lines_.size(); } // that somebody needs

private:
    using Pair = std::pair<std::string, std::string>;
    struct Line {
        std::uint64_t id = 0;
        GeoPoint from, to;
        double needed = 0, period = 1;        // s
        double asked = -1e9;                  // s
        bool waiting = false, blocked = false, beyond = false, high = false;
    };
    static Pair pairOf(const std::string& a, const std::string& b) { return a < b ? Pair{a, b} : Pair{b, a}; }

    std::map<Pair, Line> lines_;
    std::map<std::uint64_t, Pair> asked_; // the questions that are open
    std::uint64_t next_ = 0;
    double time_ = 0, answered_ = -1e9; // s
};

} // namespace flight
