#include "surface/unit.h"

#include <algorithm>

namespace surface {

using flight::kDeg;
using flight::wrapPi;

namespace {

// 5 kt for a ship, 9 km/h for a vehicle.
std::string speedText(const Model& model, double speed)
{
    return model.vessel ? std::to_string(std::lround(speed / flight::kKnot)) + " kt" : std::to_string(std::lround(speed * 3.6)) + " km/h";
}

std::string courseText(double heading)
{
    const long degrees = std::lround(flight::wrap2Pi(heading) / kDeg) % 360;
    std::string text = std::to_string(degrees);
    return std::string(3 - std::min<std::size_t>(3, text.size()), '0') + text;
}

} // namespace

Unit::Unit(std::string name, const Model& model, const GeoPoint& at, double heading, std::uint32_t seed)
    : name_(std::move(name)), model_(model), seed_(seed * 2654435761u + 1)
{
    motion_.position = at;
    motion_.heading = flight::wrap2Pi(heading);
    wantedHeading_ = motion_.heading;
}

double Unit::random()
{
    seed_ = seed_ * 1664525u + 1013904223u;
    return static_cast<double>(seed_ >> 8) / static_cast<double>(1u << 24);
}

void Unit::begin(Task task, std::string phase)
{
    task_ = task;
    from_ = motion_.position;
    phase_ = std::move(phase);
    if (task != Task::route) route_.clear(), next_ = 0;
    if (task != Task::follow) leader_.clear();
    avoiding_.clear();
}

Reply Unit::steer(double heading, double speed)
{
    if (speed < 0) return {false, "the speed cannot be negative"};
    begin(Task::course, "on course " + courseText(heading));
    wantedHeading_ = flight::wrap2Pi(heading);
    wantedSpeed_ = std::min(speed > 0 ? speed : std::max(wantedSpeed_, 0.5 * model_.cruiseSpeed()), model_.maxSpeed());
    return {true, "course " + courseText(heading) + ", " + speedText(model_, wantedSpeed_)};
}

Reply Unit::setSpeed(double speed)
{
    if (speed < 0) return {false, "the speed cannot be negative"};
    if (speed == 0) return stop();
    if (task_ == Task::follow) return {false, "it keeps the speed of " + leader_};
    if (task_ == Task::stopped || task_ == Task::hold || task_ == Task::anchor) return steer(motion_.heading, speed);
    wantedSpeed_ = std::min(speed, model_.maxSpeed());
    return {true, (speed > model_.maxSpeed() ? "that is more than it can do: " : "") + speedText(model_, wantedSpeed_)};
}

Reply Unit::followRoute(std::vector<GeoPoint> route, bool repeat, const Coast& coast)
{
    if (route.empty()) return {false, "the route has no points"};
    if (model_.vessel) {
        GeoPoint from = motion_.position;
        for (std::size_t i = 0; i < route.size(); ++i) {
            if (!coast.navigable(route[i])) return {false, "point " + std::to_string(i + 1) + " is on land"};
            double until = 0;
            // Close to a harbour the coast in the file is too coarse to judge.
            if (coast.blocked(from, route[i], &until) && until > 1500 && until < flight::distance(from, route[i]) - 1500)
                return {false, "there is land on the way to point " + std::to_string(i + 1)};
            from = route[i];
        }
    }
    begin(Task::route, "to point 1 of " + std::to_string(route.size()));
    route_ = std::move(route);
    next_ = 0;
    repeat_ = repeat;
    if (wantedSpeed_ <= 0) wantedSpeed_ = model_.cruiseSpeed();
    return {true, std::to_string(route_.size()) + (route_.size() == 1 ? " point, " : " points, ") + speedText(model_, wantedSpeed_)};
}

Reply Unit::follow(const std::string& leader, double right, double behind)
{
    if (leader == name_) return {false, "it cannot follow itself"};
    if (std::hypot(right, behind) < model_.length) return {false, "that is too close: at least " + std::to_string(std::lround(std::ceil(model_.length))) + " m"};
    begin(Task::follow, "following " + leader);
    leader_ = leader;
    right_ = right;
    behind_ = behind;
    return {true, "following " + leader};
}

Reply Unit::hold(const GeoPoint& at, const Coast& coast)
{
    if (model_.vessel && !coast.navigable(at)) return {false, "that point is on land"};
    begin(Task::hold, "going there to stay");
    place_ = at;
    if (wantedSpeed_ <= 0) wantedSpeed_ = model_.cruiseSpeed();
    return {true, "going there to stay"};
}

Reply Unit::stop()
{
    begin(Task::stopped, "stopping");
    wantedSpeed_ = 0;
    return {true, "stopping"};
}

Reply Unit::aim(double bearing, double elevation)
{
    if (!model_.turret) return {false, "it has no turret"};
    aim_ = flight::wrap2Pi(bearing);
    aimUp_ = flight::clamp(elevation, model_.gunLow, model_.gunHigh);
    return {true, "turning the turret to " + courseText(bearing)};
}

Reply Unit::stow()
{
    if (!model_.turret) return {false, "it has no turret"};
    aim_.reset();
    aimUp_ = 0;
    return {true, "turning the turret to the front"};
}

Reply Unit::setLights(Lights lights)
{
    if (model_.vessel && lights == Lights::blackout) return {false, "ships have no blackout lights; switch them off instead"};
    lights_ = lights;
    return {true, lights == Lights::off ? "lights off" : lights == Lights::blackout ? "blackout lights" : "lights on"};
}

Reply Unit::openHatch(bool open)
{
    if (!model_.hatch) return {false, "it has no hatch"};
    hatch_ = open;
    return {true, open ? "hatch open" : "hatch closed"};
}

const Trouble* Unit::find(Failure failure, int engine) const
{
    for (const Trouble& t : troubles_)
        if (t.failure == failure && (engine < 0 || t.engine == engine)) return &t;
    return nullptr;
}

bool Unit::has(Failure failure) const { return find(failure) != nullptr; }

bool Unit::burning() const
{
    return std::any_of(troubles_.begin(), troubles_.end(), [](const Trouble& t) { return t.burning; });
}

void Unit::turnTurret(double seconds)
{
    if (!model_.turret || !powered()) return;
    // The gun stays on the horizon while the hull moves below it.
    const double to = aim_ ? wrapPi(*aim_ - motion_.heading) : 0;
    const double level = aim_ ? aimUp_ - motion_.pitch * std::cos(turret_) - motion_.roll * std::sin(turret_) : 0;
    turret_ = wrapPi(turret_ + flight::clamp(wrapPi(to - turret_), -model_.turretRate * seconds, model_.turretRate * seconds));
    gun_ = flight::approach(gun_, flight::clamp(level, model_.gunLow, model_.gunHigh), model_.turretRate * seconds);
}

std::optional<Unit::Station> Unit::station(const Surroundings& around) const
{
    const auto it = std::find_if(around.others.begin(), around.others.end(), [&](const Other& o) { return o.name == leader_; });
    if (it == around.others.end()) return std::nullopt;
    // Behind where the leader goes, not where its nose points, unless it stands.
    const double way = std::hypot(it->velocity.x, it->velocity.y) > 0.5 ? std::atan2(it->velocity.y, it->velocity.x) : it->heading;
    const double c = std::cos(way), s = std::sin(way);
    return Station {flight::moved(it->position, {-behind_ * c - right_ * s, -behind_ * s + right_ * c, 0}), {it->velocity.x, it->velocity.y, 0}};
}

} // namespace surface
