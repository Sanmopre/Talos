#include "surface/watch.h"

#include <algorithm>
#include <limits>
#include <optional>

namespace surface {

using flight::kDeg;
using flight::wrapPi;

namespace {

constexpr double kInSight = 15000; // m
constexpr double kHorizon = 900;   // s that are looked ahead
constexpr double kStandOn = 200;   // s before the closest point until a ship with the right of way trusts the other one to move
constexpr double kLandAhead = 600; // s

struct Danger {
    const Other* other = nullptr;
    Vec3 to, velocity;
    double safe = 0;        // m, the distance to keep
    bool starboard = false; // whether the rules want a turn to starboard
};

struct Approach { double time = 0, distance = 0; };

Approach closest(const Vec3& to, const Vec3& relative)
{
    const double fast = dot(relative, relative);
    const double time = fast > 1e-3 ? std::max(0.0, -dot(to, relative) / fast) : 0;
    return {time, norm(to + relative * time)};
}

Vec3 along(double course, double speed) { return {speed * std::cos(course), speed * std::sin(course), 0}; }

// What the rules say about somebody whom the ship would come close to, or nothing if it may go on.
std::optional<Danger> judge(const Other& other, const Vec3& to, double safe, double course, double speed)
{
    const Vec3 theirs {other.velocity.x, other.velocity.y, 0};
    const Approach meeting = closest(to, theirs - along(course, speed));
    if (meeting.time > kHorizon || meeting.distance > safe) return std::nullopt;
    Danger danger {&other, to, theirs, safe, false};
    const double their = norm(theirs);
    if (their < 0.7) return danger; // it lies there: pass it on either side
    const double bearing = std::atan2(to.y, to.x), seen = wrapPi(bearing - course), way = std::atan2(theirs.y, theirs.x);
    const double fromThem = wrapPi(bearing + flight::kPi - way);
    const bool overtaking = std::abs(fromThem) > 112.5 * kDeg && speed > their, overtaken = std::abs(seen) > 112.5 * kDeg;
    if (overtaking) return danger;
    const bool headOn = std::abs(seen) < 15 * kDeg && std::abs(wrapPi(way - course)) > 155 * kDeg;
    const bool fromPort = !headOn && seen < 0;
    if ((overtaken || fromPort) && meeting.time > kStandOn) return std::nullopt; // the other one has to keep clear
    danger.starboard = true;
    return danger;
}

} // namespace

Advice keepClear(const std::string& name, const Motion& ship, double length, double course, double speed, double far,
                 const std::vector<Other>& others, const Coast& coast, const Advice& before)
{
    const double usual = std::max(speed, 0.5);
    std::vector<Danger> dangers;
    for (const Other& other : others) {
        if (!other.atSea || other.name == name || std::abs(other.position.lat - ship.position.lat) > 0.2) continue;
        Vec3 to = offsetNed(ship.position, other.position);
        to.z = 0;
        const double away = norm(to);
        if (away > kInSight) continue;
        const double safe = std::max(4 * length, std::min(700.0, 60 + 45 * usual));
        // Those who sail together already are close on purpose.
        if (away < safe && std::abs(wrapPi(std::atan2(other.velocity.y, other.velocity.x) - course)) < 30 * kDeg && std::abs(norm(other.velocity) - speed) < 3) continue;
        if (const auto danger = judge(other, to, std::min(safe, std::max(1.5 * length, 0.9 * away)), course, usual)) dangers.push_back(*danger);
    }
    const bool watchLand = !coast.empty() && !coast.land(ship.position);
    const double ahead = std::min(far, std::max(2000.0, kLandAhead * usual));

    Advice best {course, false, {}};
    // How much too close to the land a course leads, 0 to 1. A route may end closer to it.
    const double margin = std::max(700.0, 4 * length);
    const auto tight = [&](double way) {
        double worst = 0;
        for (const double part : {0.15, 0.35, 0.6, 1.0})
            if (watchLand && part * ahead < far - 1500) worst = std::max(worst, 1 - coast.away(moved(ship.position, along(way, part * ahead)), margin) / margin);
        return worst;
    };
    double least = std::numeric_limits<double>::max();
    const double last = before.avoiding.empty() ? 0 : wrapPi(before.course - course);
    bool land = false;
    for (int step = 0; step <= 24; ++step) {
        const double aside = ((step + 1) / 2) * (step % 2 ? 1 : -1) * 10 * kDeg, way = course + aside;
        double cost = 0.4 * std::abs(aside) + 0.25 * std::min(1.0, std::abs(wrapPi(aside - last)));
        for (const Danger& d : dangers) {
            const Approach meeting = closest(d.to, d.velocity - along(way, usual));
            if (meeting.distance < d.safe && meeting.time < kHorizon) cost += 4 + 10 * (1 - meeting.distance / d.safe) * (1 - 0.6 * meeting.time / kHorizon);
            if (d.starboard && aside < 0) cost += 2.5;
        }
        double until = 0;
        if (watchLand && coast.blocked(ship.position, moved(ship.position, along(way, ahead)), &until)) {
            if (step == 0) land = true;
            cost += 8 + 30 * (1 - until / ahead);
        } else if (const double close = tight(way); close > 0) {
            if (step == 0) land = true;
            cost += 5 * close;
        }
        if (cost < least) least = cost, best.course = flight::wrap2Pi(way);
        if (step == 0 && dangers.empty() && !land) return best;
    }
    // Nothing helps: better to wait than to run into it.
    best.stop = least > 25;
    if (!dangers.empty()) best.avoiding = std::min_element(dangers.begin(), dangers.end(), [](const Danger& a, const Danger& b) { return norm(a.to) < norm(b.to); })->other->name;
    else best.avoiding = "land";
    return best;
}

} // namespace surface
