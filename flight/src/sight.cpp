#include "flight/sight.h"

#include <algorithm>

namespace flight {

namespace {

constexpr double kEarth = 6371000 * 4.0 / 3; // m: the usual radius with which rays that bend can be taken as straight
constexpr double kHighest = 8900;            // m. No mountain is higher.
constexpr double kNoAnswer = 5;              // s until a question counts as lost
constexpr double kForgotten = 5;             // s after which a line that nobody needs is dropped
constexpr double kSilence = 15;              // s without any answer at all, after which the old ones count no more

} // namespace

bool Sight::beyondHorizon(const GeoPoint& a, const GeoPoint& b)
{
    const auto reach = [](double height) { return std::sqrt(2 * kEarth * std::max(0.0, height)); };
    return distance(a, b) > reach(a.alt) + reach(b.alt);
}

void Sight::need(const std::string& a, const GeoPoint& atA, const std::string& b, const GeoPoint& atB, double period)
{
    if (a == b) return;
    Line& line = lines_[pairOf(a, b)];
    const bool first = line.id == 0;
    if (first) line.id = ++next_;
    // In the same moment the shorter period counts.
    line.period = first || line.needed < time_ ? period : std::min(line.period, period);
    line.needed = time_;
    line.from = a < b ? atA : atB;
    line.to = a < b ? atB : atA;
    line.beyond = beyondHorizon(atA, atB);
    const double away = distance(atA, atB), sag = away * away / (8 * kEarth);
    line.high = std::min(atA.alt, atB.alt) - sag > kHighest;
}

bool Sight::clear(const std::string& a, const std::string& b) const
{
    const auto it = lines_.find(pairOf(a, b));
    if (it == lines_.end()) return true;
    const Line& line = it->second;
    if (line.beyond) return false;
    return line.high || !line.blocked || time_ - answered_ > kSilence;
}

std::vector<Sightline> Sight::ask(std::size_t most)
{
    std::vector<std::pair<double, Pair>> due; // how many periods late, as a negative number, and which
    for (const auto& [pair, line] : lines_) {
        if (line.beyond || line.high || (line.waiting && time_ - line.asked < kNoAnswer)) continue;
        const double late = (time_ - line.asked) / line.period;
        if (late >= 1) due.emplace_back(-late, pair);
    }
    const std::size_t count = std::min(most, due.size());
    std::partial_sort(due.begin(), due.begin() + std::ptrdiff_t(count), due.end());
    std::vector<Sightline> questions;
    for (std::size_t i = 0; i < count; ++i) {
        Line& line = lines_.at(due[i].second);
        line.waiting = true;
        line.asked = time_;
        asked_[line.id] = due[i].second;
        questions.push_back({line.id, line.from, line.to});
    }
    return questions;
}

void Sight::learn(std::uint64_t id, std::optional<bool> clear)
{
    const auto open = asked_.find(id);
    if (open == asked_.end()) return;
    const auto it = lines_.find(open->second);
    asked_.erase(open);
    if (it == lines_.end() || it->second.id != id) return;
    it->second.waiting = false;
    if (!clear) return; // what was known before stays, for a while
    it->second.blocked = !*clear;
    answered_ = time_;
}

void Sight::advance(double seconds)
{
    time_ += seconds;
    for (auto it = lines_.begin(); it != lines_.end();) {
        if (time_ - it->second.needed <= kForgotten) {
            ++it;
            continue;
        }
        asked_.erase(it->second.id);
        it = lines_.erase(it);
    }
}

} // namespace flight
