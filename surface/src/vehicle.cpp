#include "surface/vehicle.h"

#include <algorithm>

namespace surface {

using flight::approach;
using flight::clamp;
using flight::kDeg;
using flight::kGravity;
using flight::wrapPi;

namespace {

constexpr double kStep = 1.0 / 120; // s
constexpr double kGearbox = 0.88;   // how much of the power arrives
constexpr double kFirm = 2.2;       // and for one that was not
constexpr double kGentle = 1.4;     // m/s^2 for a stop that was planned
constexpr double kAside = 2.6;      // m/s^2 sideways that the driver likes at most

} // namespace

Vehicle::Vehicle(std::string name, const Model& model, const GeoPoint& at, double heading, std::uint32_t seed) : Unit(std::move(name), model, at, heading, seed)
{
    fuel_ = model_.car.fuel * (0.7 + 0.3 * random());
    level_ = z_ = at.alt;
    turning_ = model_.car.idle;
    bump_ = 1000 * random();
}

double Vehicle::grip() const
{
    switch (soil_) {
    case Soil::paved: return model_.car.tracked ? 0.7 : 0.8;
    case Soil::soft: return model_.car.tracked ? 0.6 : 0.4;
    case Soil::water: return 0.3;
    default: return model_.car.tracked ? 0.75 : 0.6;
    }
}

double Vehicle::resistance() const
{
    const bool tracks = model_.car.tracked;
    switch (soil_) {
    case Soil::paved: return tracks ? 0.025 : 0.012;
    case Soil::soft: return tracks ? 0.08 : 0.11;
    case Soil::firm: return tracks ? 0.045 : 0.04;
    default: return tracks ? 0.03 : 0.02;
    }
}

void Vehicle::step(double seconds, Surroundings& around)
{
    look(seconds, around);
    for (double left = seconds; left > 1e-6; left -= kStep) {
        const double dt = std::min(left, kStep);
        run(drive(dt, around), dt, around);
        turnTurret(dt);
    }
}

void Vehicle::block(const std::string& why)
{
    if (blocked_ != why) say(why);
    blocked_ = why;
}

// ---- the driver ----

void Vehicle::look(double seconds, Surroundings& around)
{
    const VehicleModel& m = model_.car;
    const double c = std::cos(motion_.heading), s = std::sin(motion_.heading);
    const auto at = [&](double ahead, double right) { return moved(motion_.position, {ahead * c - right * s, ahead * s + right * c, 0}); };
    // Under the wheels, and the strip that they come to within two seconds.
    const double l = 0.5 * m.wheelbase, w = 0.5 * m.track;
    for (const double right : {-w, w}) {
        for (const double ahead : {-l, l}) around.ground.need(at(ahead, right), 0);
        for (double ahead = l + Ground::kSquare; ahead < l + 6 + 2 * std::abs(u_); ahead += Ground::kSquare) around.ground.need(at(ahead, right), ahead / std::max(1.0, std::abs(u_)));
    }
    const double far = std::min(220.0, 8 + u_ * u_ / (2 * kFirm));
    for (double ahead = l + 6 + 2 * std::abs(u_); ahead < l + far; ahead += 2 * Ground::kSquare) around.ground.need(at(ahead, 0), 2);
    if ((untilLook_ -= seconds) > 0) return;
    untilLook_ = 0.2;

    most_ = 1e9;
    Passing passing;
    avoiding_.clear();
    std::string why;
    const double stopping = 6 + u_ * u_ / (2 * kGentle);
    // The ground ahead. What nobody knows is taken for good.
    const double wanted = task_ == Task::stopped ? 0 : wantedSpeed_;
    if (wanted > 0) {
        GeoPoint before = motion_.position;
        std::optional<double> last = around.ground.height(before);
        for (double ahead = l + 5; ahead < l + std::max(far, 12.0); ahead += 5) {
            const GeoPoint there = at(ahead, 0);
            const Soil soil = around.ground.soil(there);
            const auto height = around.ground.height(there);
            const bool sea = soil == Soil::water || (soil == Soil::unknown && !around.coast.empty() && !around.coast.land(there) && around.coast.away(there, 2500) > 1500);
            if (sea && m.swims <= 0) why = "there is water ahead";
            else if (height && last && std::atan(std::abs(*height - *last) / (ahead - l > 5.1 ? 5.0 : ahead)) > m.steepest) why = "it is too steep ahead";
            if (!why.empty()) {
                most_ = std::sqrt(2 * kFirm * std::max(0.0, ahead - l - 6));
                break;
            }
            last = height;
        }
    }
    // Others on the way.
    for (const Other& o : around.others) {
        if (!o.onLand || o.name == name_ || std::abs(o.position.lat - motion_.position.lat) > 0.003) continue;
        const Vec3 to = offsetNed(motion_.position, o.position);
        const double ahead = to.x * c + to.y * s, right = to.y * c - to.x * s;
        const double gap = ahead - 0.5 * model_.length - 6, wide = 0.5 * model_.beam + 2.5;
        const double their = o.velocity.x * c + o.velocity.y * s;
        if (norm(o.velocity) < 0.5 && o.name != leader_ && ahead > -6 && gap < stopping + 25 && std::abs(right) < wide + 5) {
            // Past it on the side with more room, and the same side until it is done.
            const double side = o.name == passing_.who ? passing_.side : right > 0 ? -1 : 1, room = right + side * (wide + 4);
            if (passing.who.empty()) passing = {o.name, side, ahead > 2 ? std::atan2(room, std::max(ahead - 4, 6.0)) : 0};
            most_ = std::min(most_, 4 + std::sqrt(2 * kGentle * std::max(0.0, gap)));
            avoiding_ = o.name;
            if (std::abs(right) < 0.5 * model_.beam + 1 && gap < -2 && ahead > 0) most_ = 0;
            continue;
        }
        if (ahead < 0 || gap > stopping + 25 || std::abs(right) > wide) continue;
        const double may = std::max(0.0, their) + std::sqrt(2 * kGentle * std::max(0.0, gap));
        if (may < most_) most_ = may, avoiding_ = o.name;
    }
    passing_ = passing;
    if (why.empty()) blocked_.clear();
    else if (most_ < 1 || std::abs(u_) < 0.5) block(why);
}

double Vehicle::behindTrail(const Surroundings& around, Vec3& aim)
{
    const auto it = std::find_if(around.others.begin(), around.others.end(), [&](const Other& o) { return o.name == leader_; });
    if (trailOf_ != leader_) trail_.clear(), trailOf_ = leader_;
    if (trail_.empty() || flight::distance(trail_.back(), it->position) > 3) trail_.push_back(it->position);
    const double reach = 4 + 0.8 * std::abs(u_) + 0.5 * model_.car.wheelbase;
    std::size_t first = 0;
    while (first + 1 < trail_.size() && flight::distance(motion_.position, trail_[first]) < reach) ++first;
    trail_.erase(trail_.begin(), trail_.begin() + static_cast<std::ptrdiff_t>(first));
    if (trail_.size() > 2000) trail_.erase(trail_.begin(), trail_.end() - 1); // too far behind to be a column
    aim = offsetNed(motion_.position, trail_.front());
    const double last = flight::distance(trail_.back(), it->position);
    return norm(aim) + 3 * static_cast<double>(trail_.size() - 1) + last - std::abs(behind_);
}

Vehicle::Controls Vehicle::drive(double, const Surroundings& around)
{
    const VehicleModel& m = model_.car;
    Controls controls;
    const double field = soil_ == Soil::firm || soil_ == Soil::soft ? m.fieldSpeed : soil_ == Soil::water ? m.swims : m.roadSpeed;
    double speed = std::min(wantedSpeed_, field), course = wantedHeading_, off = 0;
    const double reach = 0.5 * m.wheelbase + clamp(1.1 * std::abs(u_), 5, 35); // how far ahead of it the driver aims
    const auto towards = [&](const Vec3& to) { course = std::atan2(to.y, to.x), off = std::hypot(to.x, to.y); };

    if (task_ == Task::route || task_ == Task::hold) {
        const bool route = task_ == Task::route, final = !route || (next_ + 1 == route_.size() && !repeat_);
        const GeoPoint& to = route ? route_[next_] : place_;
        const Vec3 rest = offsetNed(motion_.position, to), leg = offsetNed(from_, to);
        const double left = std::hypot(rest.x, rest.y), whole = std::hypot(leg.x, leg.y);
        if (whole > 1) {
            // Along the line of the leg, `reach` ahead of where it is now.
            const Vec3 way {leg.x / whole, leg.y / whole, 0}, done = leg - rest;
            const double along = std::min(whole, dot(done, way) + reach);
            towards(way * along - Vec3 {done.x, done.y, 0});
            if (left < reach || along >= whole) towards(rest);
        } else towards(rest);
        double cut = 3;
        if (!final) {
            const Vec3 then = offsetNed(to, route_[(next_ + 1) % route_.size()]);
            const double turn = std::abs(wrapPi(std::atan2(then.y, then.x) - std::atan2(leg.y, leg.x))), half = std::tan(std::min(turn, 2.6) / 2);
            const double radius = std::max(1.3 * m.turningCircle, 12 / std::max(0.05, half));
            cut = std::min(14.0, radius * half) + 2;
            speed = std::min(speed, std::sqrt(kAside * radius + 2 * kGentle * std::max(0.0, left - cut)));
        } else speed = std::min(speed, std::sqrt(2 * kGentle * std::max(0.0, left - 2)));
        if (left < cut || (whole > 1 && dot(rest, leg) < 0 && left < 3 * m.turningCircle)) {
            if (final) {
                say(route ? "arrived at the end of the route" : "arrived");
                begin(Task::stopped, "waiting");
                wantedSpeed_ = 0;
                speed = 0;
            } else {
                from_ = to;
                next_ = (next_ + 1) % route_.size();
                phase_ = "to point " + std::to_string(next_ + 1) + " of " + std::to_string(route_.size());
            }
        }
    } else if (task_ == Task::follow) {
        if (const auto to = station(around)) {
            const Vec3 rest = offsetNed(motion_.position, to->at);
            const double left = std::hypot(rest.x, rest.y), fast = std::hypot(to->velocity.x, to->velocity.y);
            const double c = std::cos(motion_.heading), s = std::sin(motion_.heading), ahead = rest.x * c + rest.y * s;
            const bool there = left < 0.7 * std::abs(behind_) + 4;
            phase_ = there ? "in the column behind " + leader_ : "joining " + leader_;
            wantedSpeed_ = m.roadSpeed;
            if (right_ == 0) {
                // In its tracks, so that a column goes round corners.
                Vec3 aim;
                const double late = behindTrail(around, aim);
                towards(aim);
                speed = clamp(fast + 0.35 * late, 0, field);
                if (fast < 0.3 && late < 4) speed = 0;
            } else {
                towards(rest);
                speed = std::min(field, ahead > 0 ? fast + 0.35 * ahead : std::max(0.0, fast + 0.5 * ahead));
                if (fast < 0.3 && left < 6) speed = 0;
                if (left < 5 || ahead < 0) course = fast > 0.5 ? std::atan2(to->velocity.y, to->velocity.x) : motion_.heading, off = 20;
            }
        } else {
            say("cannot see " + leader_ + " any more");
            begin(Task::stopped, "waiting");
            wantedSpeed_ = speed = 0;
        }
    } else if (task_ == Task::stopped) {
        speed = 0;
        course = motion_.heading;
        if (phase_ == "stopping" && std::abs(u_) < 0.1) phase_ = "stopped";
    }
    if (task_ != Task::course) wantedHeading_ = flight::wrap2Pi(course);

    if (has(Failure::trackLost)) speed = m.tracked ? 0 : std::min(speed, 6.0);
    speed = std::min(speed, most_);
    double error = wrapPi(course - motion_.heading);
    // Around somebody who stands there.
    if (!passing_.who.empty() && speed > 0) error = passing_.bearing;
    if (speed > 0.1) {
        const double bend = 2 * std::sin(clamp(error, -flight::kPi / 2, flight::kPi / 2)) / std::max(reach, 4.0);
        controls.bend = clamp(bend, -1 / m.turningCircle, 1 / m.turningCircle);
        speed = std::min(speed, std::sqrt(kAside / std::max(1e-3, std::abs(controls.bend))));
        if (m.tracked && std::abs(error) > 50 * kDeg) speed = std::min(speed, 1.0); // turn on the spot first
    }

    const double weight = m.mass * kGravity;
    const double wanted = clamp((speed < u_ ? 4 : 1.2) * (speed - u_), most_ < u_ ? -0.7 * m.braking : -1.3 * kGentle, 2.5);
    const double need = m.mass * wanted + weight * (std::sin(slopeAhead_) + resistance()) + 0.6 * m.drag * u_ * u_;
    if (speed < 0.05 && std::abs(u_) < 0.25) controls.brake = 1;
    else if (need >= 0) controls.throttle = need;
    else controls.brake = clamp(-need / (m.mass * m.braking), 0, 1);
    return controls;
}

// ---- engine, gears and ground ----

void Vehicle::run(const Controls& controls, double dt, const Surroundings& around)
{
    const VehicleModel& m = model_.car;
    const double weight = m.mass * kGravity * std::cos(slopeAhead_);

    // The gears change by themselves, and for a moment nothing pulls.
    const double wheel = std::abs(u_) * m.gears[static_cast<std::size_t>(gear_)] / m.wheelRadius;
    if (shifting_ > 0) shifting_ -= dt;
    else if (wheel > 0.95 * m.rated && gear_ + 1 < static_cast<int>(m.gears.size())) ++gear_, shifting_ = 0.35;
    else if (gear_ > 0 && std::abs(u_) * m.gears[static_cast<std::size_t>(gear_ - 1)] / m.wheelRadius < 0.72 * m.rated) --gear_, shifting_ = 0.2;
    const double ratio = m.gears[static_cast<std::size_t>(gear_)] / m.wheelRadius, geared = std::abs(u_) * ratio;

    // The converter lets the engine turn faster than the gears at the start, and pulls all the harder for it.
    const double able = warm_ > 120 ? 0.5 : 1;
    const double turns = std::max(geared, engineRuns() ? m.idle + (controls.throttle > 0 ? 0.55 * (m.rated - m.idle) : 0) : 0);
    turning_ += (std::min(turns, m.most) - turning_) * std::min(1.0, dt / 0.25);
    const double torque = engineRuns() && turning_ < 1.02 * m.most ? std::min(m.torque, m.engine.power / std::max(1.0, turning_)) * able : 0;
    const double slip = 1 - std::min(1.0, geared / std::max(1.0, turning_));
    const double pull = torque * (1 + 1.0 * slip) * ratio * kGearbox * (shifting_ > 0 ? 0.2 : 1);
    const double most = grip() * weight, force = std::min({controls.throttle, pull, most});

    const double brakes = has(Failure::brakeFailure) ? 0.12 : 1;
    const double rolling = resistance() * weight * (soil_ == Soil::water ? 0 : 1) + (soil_ == Soil::water ? 0.5 * 1000 * 0.8 * model_.beam * 1.2 * u_ * u_ : 0);
    const double scrub = m.tracked ? 0.12 * weight * std::min(1.0, std::abs(r_)) : 0; // tracks slide sideways in turns
    const double hold = std::min(controls.brake * m.braking * m.mass * brakes, most) + rolling + scrub + 0.6 * m.drag * u_ * u_ + (engineRuns() ? 0 : 0.02 * weight);
    const double down = -m.mass * kGravity * std::sin(slopeAhead_);
    double ahead = (force + down) / m.mass;
    // What holds only ever slows down.
    const double free = u_ + ahead * dt, slower = hold / m.mass * dt;
    const double next = std::abs(free) <= slower ? 0 : free - (free > 0 ? slower : -slower);
    ahead = (next - u_) / dt;
    u_ = next;
    braking_ = controls.brake > 0.02 && (std::abs(u_) > 0.1 || controls.brake < 1);

    // Turning: with the wheels, as far as they hold, or with one track against the other.
    if (!has(Failure::steeringStuck)) wheel_ = approach(wheel_, std::atan(controls.bend * m.wheelbase), 0.7 * dt);
    const double bend = std::tan(wheel_) / m.wheelbase / (1 + 0.0012 * u_ * u_) + (has(Failure::trackLost) && !m.tracked ? 0.004 : 0);
    double turn = u_ * bend;
    if (m.tracked && std::abs(u_) < 2 && controls.bend != 0 && engineRuns() && !has(Failure::trackLost)) turn = clamp(3 * controls.bend * m.turningCircle, -0.45, 0.45);
    const double limit = grip() * kGravity / std::max(1.0, std::abs(u_));
    r_ += (clamp(turn, -limit, limit) - r_) * std::min(1.0, dt / 0.18);

    // Heat, fuel and electricity.
    power_ = engineRuns() ? std::min(m.engine.power, force * std::abs(u_) / kGearbox + 0.05 * m.engine.power) : 0;
    const double idle = m.engine.turbine ? 0.25 : 0.03;
    fuel_ -= (power_ + (engineRuns() ? idle * m.engine.power : 0)) * m.engine.consumption / 3.6e6 * dt + (has(Failure::fuelLeak) ? m.fuel / 600 * dt : 0);
    if (fuel_ <= 0) {
        fuel_ = 0;
        if (!dry_) dry_ = true, say("out of fuel");
    }
    const double to = engineRuns() ? 78 + 22 * power_ / m.engine.power + (has(Failure::coolantLeak) ? 90 : 0) : 20;
    warm_ += (to - warm_) * std::min(1.0, dt / (has(Failure::coolantLeak) ? 90 : 200));
    if (warm_ > 140 && !engineOff_) {
        engineOff_ = true;
        troubles_.push_back({Failure::engineFailure, 0});
        say("the engine has overheated and stopped");
    }
    for (Trouble& t : troubles_)
        if (t.burning && (heat_ -= dt / 75) <= 0) t.burning = false, say("the fire is out");

    sway(ahead, u_ * r_, dt, around);
}

// The body on its springs, over the ground that is known, with bumps that are made up.
void Vehicle::sway(double ahead, double aside, double dt, const Surroundings& around)
{
    const VehicleModel& m = model_.car;
    Motion now = motion_;
    now.heading = flight::wrap2Pi(motion_.heading + r_ * dt);
    const double c = std::cos(now.heading), s = std::sin(now.heading), l = 0.5 * m.wheelbase, w = 0.5 * m.track;
    const double flat = u_ * std::cos(slopeAhead_);
    now.position = moved(motion_.position, {flat * c * dt, flat * s * dt, 0});
    gone_ += std::abs(u_) * dt;

    const auto at = [&](double x, double y) { return moved(now.position, {x * c - y * s, x * s + y * c, 0}); };
    const auto front = around.ground.height(at(l, 0)), back = around.ground.height(at(-l, 0)), left = around.ground.height(at(0, -w)), right = around.ground.height(at(0, w));
    if (const Soil soil = around.ground.soil(now.position); soil != Soil::unknown) soil_ = soil;
    if (front && back && left && right) {
        level_ = 0.25 * (*front + *back + *left + *right);
        const double some = std::min(1.0, dt / 0.08);
        slopeAhead_ += (std::atan2(*front - *back, m.wheelbase) - slopeAhead_) * some;
        slopeAside_ += (std::atan2(*left - *right, m.track) - slopeAside_) * some;
        // The first news about the ground puts it there. After that it drives.
        if (!known_ || std::abs(z_ - level_) > 8) z_ = level_, zRate_ = 0, pitch_ = slopeAhead_, roll_ = slopeAside_;
        known_ = true;
    }
    if (soil_ == Soil::water) level_ -= 0.45 * model_.height;

    const double rough = soil_ == Soil::soft ? 0.05 : soil_ == Soil::firm ? 0.03 : 0.004, x = gone_ + bump_;
    const double bumps = rough * (0.5 * std::sin(1.9 * x) + 0.7 * std::sin(0.83 * x + 1) + std::sin(0.31 * x + 2));
    const double nod = rough / m.wheelbase * (std::sin(1.3 * x) + std::sin(0.57 * x + 4)), rock = rough / m.track * (0.6 * std::sin(0.9 * x + 3) + 0.8 * std::sin(0.41 * x));

    const double f = m.springs, damp = 2 * 0.5 * f;
    zRate_ += (f * f * (level_ + bumps - z_) - damp * (zRate_ - u_ * std::sin(slopeAhead_))) * dt;
    z_ += zRate_ * dt;
    // It nods when it brakes and leans outward in a turn.
    const double swing = 0.09 * model_.length * model_.length, tip = 0.13 * model_.beam * model_.beam;
    pitchRate_ += (f * f * (slopeAhead_ + nod + clamp(m.centre * ahead / (f * f * swing), -0.08, 0.08) - pitch_) - damp * pitchRate_) * dt;
    pitch_ += pitchRate_ * dt;
    rollRate_ += (f * f * (slopeAside_ + rock - clamp(m.centre * aside / (f * f * tip), -0.12, 0.12) - roll_) - damp * rollRate_) * dt;
    roll_ += rollRate_ * dt;

    now.position.alt = z_;
    now.velocity = {flat * c, flat * s, -zRate_};
    const double some = std::min(1.0, dt / 0.1);
    now.acceleration = motion_.acceleration + ((now.velocity - motion_.velocity) * (1 / dt) - motion_.acceleration) * some;
    now.pitch = pitch_;
    now.roll = roll_;
    now.rates = {rollRate_ - r_ * std::sin(pitch_), pitchRate_ * std::cos(roll_) + r_ * std::sin(roll_) * std::cos(pitch_), r_ * std::cos(roll_) * std::cos(pitch_) - pitchRate_ * std::sin(roll_)};
    motion_ = now;
}

// ---- damage ----

Reply Vehicle::fail(Failure failure, int)
{
    if (has(failure)) return {false, "that has happened already"};
    Trouble trouble {failure};
    const char* what = nullptr;
    switch (failure) {
    case Failure::engineFailure: engineOff_ = true, trouble.engine = 0, what = "the engine has failed"; break;
    case Failure::engineFire: engineOff_ = true, heat_ = 1, trouble.engine = 0, trouble.burning = true, what = "the engine is on fire"; break;
    case Failure::fuelLeak: what = "losing fuel"; break;
    case Failure::steeringStuck: what = "the steering is stuck"; break;
    case Failure::powerLoss: what = "no electricity"; break;
    case Failure::trackLost: what = model_.car.tracked ? "a track has come off" : "a tyre is flat"; break;
    case Failure::coolantLeak: what = "losing coolant"; break;
    case Failure::brakeFailure: what = "the brakes have failed"; break;
    default: return {false, "that cannot happen to a vehicle"};
    }
    troubles_.push_back(trouble);
    say(what);
    return {true, what};
}

Reply Vehicle::repair()
{
    troubles_.clear();
    engineOff_ = dry_ = false;
    heat_ = 0;
    warm_ = std::min(warm_, 90.0);
    fuel_ = std::max(fuel_, 0.9 * model_.car.fuel);
    return {true, "everything works again"};
}

double Vehicle::damage() const
{
    double sum = 0;
    for (const Trouble& t : troubles_) sum += t.burning ? 0.6 : t.failure == Failure::engineFire ? 0.5 : t.failure == Failure::trackLost ? 0.2 : 0;
    return std::min(0.9, sum);
}

std::vector<Shaft> Vehicle::shafts() const { return {{power_ / model_.car.engine.power, turning_ / (2 * flight::kPi) * 60, engineRuns()}}; }

std::vector<Gauge> Vehicle::gauges() const
{
    const VehicleModel& m = model_.car;
    const Level engine = heat_ > 0 ? Level::alarm : engineOff_ ? Level::warning : engineRuns() ? Level::good : Level::off;
    const double left = 100 * fuel_ / m.fuel;
    std::vector<Gauge> list {
        {"Engine", "Speed", std::round(turning_ / (2 * flight::kPi) * 6) * 10, "rpm", engine},
        {"Engine", "Power", std::round(power_ / 1000), "kW", engine},
        {"Engine", "Temperature", std::round(warm_), "°C", warm_ > 120 ? Level::alarm : warm_ > 108 ? Level::warning : Level::good},
        {"Engine", "Gear", static_cast<double>(std::abs(u_) < 0.1 ? 0 : gear_ + 1), "of " + std::to_string(m.gears.size()), Level::good},
        {"Engine", "Fuel", std::round(fuel_), "kg", left < 5 ? Level::alarm : left < 20 || has(Failure::fuelLeak) ? Level::warning : Level::good},
        {"Drive", "Steering", std::round(wheel_ / kDeg), "°", has(Failure::steeringStuck) ? Level::alarm : Level::good},
        {"Drive", "Brakes", braking_ || std::abs(u_) < 0.1 ? 1.0 : 0.0, "", has(Failure::brakeFailure) ? Level::alarm : Level::good},
        {"Drive", m.tracked ? "Tracks" : "Tyres", has(Failure::trackLost) ? 1.0 : 0.0, "damaged", has(Failure::trackLost) ? Level::alarm : Level::good},
        {"Drive", "Slope", std::round(slopeAhead_ / kDeg), "°", Level::good},
        {"Electricity", "Batteries", powered() ? engineRuns() ? 28.0 : 24.5 : 0.0, "V", powered() ? Level::good : Level::alarm},
    };
    if (model_.turret) {
        list.push_back({"Turret", "Bearing", std::round(turret_ / kDeg), "°", powered() ? Level::good : Level::off});
        list.push_back({"Turret", "Gun", std::round(gun_ / kDeg), "°", powered() ? Level::good : Level::off});
    }
    return list;
}

} // namespace surface
