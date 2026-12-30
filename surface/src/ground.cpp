#include "surface/ground.h"

#include <algorithm>

namespace surface {

namespace {

constexpr double kPerDegree = 111320; // m
constexpr double kPatience = 2;       // s for an answer
constexpr double kAgain = 5;          // s until a place without an answer is asked for again
constexpr double kFresh = 45;         // s that a height is good for: Iris shows finer ground when a camera comes closer
constexpr std::size_t kMost = 300000;
constexpr std::int64_t kHalf = 1 << 23;

// Squares get their width in degrees from the whole degree of latitude that they are in.
double lonStep(double latitude) { return Ground::kSquare / (kPerDegree * std::max(0.02, std::cos(std::floor(latitude) * flight::kDeg))); }
constexpr double kLatStep = Ground::kSquare / kPerDegree;

std::uint64_t idOf(std::int64_t row, std::int64_t column, int band)
{
    return (static_cast<std::uint64_t>(band + 90) << 48) | (static_cast<std::uint64_t>(row + kHalf) << 24) | static_cast<std::uint64_t>(column + kHalf);
}

} // namespace

std::array<std::uint64_t, 4> Ground::corners(const GeoPoint& at, double& north, double& east)
{
    const double y = at.lat / kLatStep, x = at.lon / lonStep(at.lat);
    const auto row = static_cast<std::int64_t>(std::floor(y)), column = static_cast<std::int64_t>(std::floor(x));
    const int band = static_cast<int>(std::floor(at.lat));
    north = y - static_cast<double>(row);
    east = x - static_cast<double>(column);
    return {idOf(row, column, band), idOf(row, column + 1, band), idOf(row + 1, column, band), idOf(row + 1, column + 1, band)};
}

GeoPoint Ground::place(std::uint64_t id)
{
    const double band = static_cast<double>(id >> 48) - 90;
    const auto row = static_cast<std::int64_t>((id >> 24) & 0xFFFFFF) - kHalf, column = static_cast<std::int64_t>(id & 0xFFFFFF) - kHalf;
    return {static_cast<double>(row) * kLatStep, static_cast<double>(column) * lonStep(band), 0};
}

std::optional<double> Ground::height(const GeoPoint& at) const
{
    double north = 0, east = 0;
    const auto ids = corners(at, north, east);
    const double shares[] = {(1 - north) * (1 - east), (1 - north) * east, north * (1 - east), north * east};
    double sum = 0, weight = 0;
    for (int i = 0; i < 4; ++i) {
        const auto it = spots_.find(ids[static_cast<std::size_t>(i)]);
        if (it == spots_.end() || !it->second.height) continue;
        const double share = shares[i] + 1e-6;
        sum += share * *it->second.height;
        weight += share;
    }
    return weight > 0 ? std::optional<double>(sum / weight) : std::nullopt;
}

Soil Ground::soil(const GeoPoint& at) const
{
    double north = 0, east = 0;
    const auto ids = corners(at, north, east);
    const auto it = spots_.find(ids[(north > 0.5 ? 2 : 0) + (east > 0.5 ? 1 : 0)]);
    return it == spots_.end() ? Soil::unknown : it->second.soil;
}

std::optional<double> Ground::sea(const GeoPoint& at) const
{
    const Water* best = nullptr;
    double nearest = 100000;
    for (const auto& [id, water] : waters_)
        if (std::abs(water.at.lat - at.lat) < 1)
            if (const double d = flight::distance(water.at, at); d < nearest) nearest = d, best = &water;
    return best ? std::optional<double>(best->level) : std::nullopt;
}

void Ground::need(const GeoPoint& at, double seconds)
{
    double north = 0, east = 0;
    for (const std::uint64_t id : corners(at, north, east)) {
        const auto it = spots_.find(id);
        if (it != spots_.end()) {
            const Spot& s = it->second;
            if (time_ - s.asked < kPatience) continue;
            if (time_ - s.answered < (s.height ? kFresh : kAgain)) continue;
            if (s.height) seconds += 5; // the old height will do for a while
        }
        const auto [wish, fresh] = wishes_.emplace(id, seconds);
        if (!fresh) wish->second = std::min(wish->second, seconds);
    }
}

std::vector<GroundQuestion> Ground::ask(std::size_t most)
{
    std::vector<std::pair<double, std::uint64_t>> open;
    open.reserve(wishes_.size());
    for (const auto& [id, urgency] : wishes_) open.emplace_back(urgency, id);
    const auto middle = open.begin() + static_cast<std::ptrdiff_t>(std::min(most, open.size()));
    std::partial_sort(open.begin(), middle, open.end());
    std::vector<GroundQuestion> questions;
    for (auto it = open.begin(); it != middle; ++it) {
        spots_[it->second].asked = time_;
        questions.push_back({it->second, place(it->second)});
    }
    wishes_.clear(); // whoever still needs the rest says so again
    return questions;
}

void Ground::learn(std::uint64_t id, std::optional<double> height, Soil soil)
{
    Spot& s = spots_[id];
    s.asked = -1e9;
    s.answered = time_;
    if (!height) return;
    s.height = height;
    s.soil = soil;
    if (soil != Soil::water) return;
    const GeoPoint at = place(id);
    const auto key = (static_cast<std::uint64_t>((at.lat + 90) * 10) << 32) | static_cast<std::uint64_t>((at.lon + 180) * 10);
    waters_[key] = {at, *height};
}

void Ground::advance(double seconds)
{
    time_ += seconds;
    if (spots_.size() < kMost) return;
    for (auto it = spots_.begin(); it != spots_.end();)
        if (time_ - it->second.answered > kFresh && time_ - it->second.asked > kFresh) it = spots_.erase(it);
        else ++it;
}

} // namespace surface
