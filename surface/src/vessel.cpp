#include "surface/vessel.h"

#include <algorithm>

namespace surface {

using flight::approach;
using flight::clamp;
using flight::kDeg;
using flight::kGravity;
using flight::kKnot;
using flight::kPi;
using flight::wrapPi;

namespace {

constexpr double kStep = 0.05;    // s
constexpr double kHardOver = 35 * kDeg;
constexpr double kWater = 1025;   // kg/m^3
constexpr double kChain = 120;    // m from the anchor to the bow
constexpr double kWeighing = 45;  // s to get the anchor up or down

// How the thrust and the torque of a propeller grow with its speed, and fall as the ship gets faster. Both are 1 at full speed.
constexpr double kPull = 2.2, kPullLost = 1.2, kTorque = 1.6, kTorqueLost = 0.6;
constexpr double kInertia = 3; // s that the shafts need to follow

double sign(double v) { return v < 0 ? -1 : 1; }

} // namespace

Vessel::Vessel(std::string name, const Model& model, const GeoPoint& at, double heading, std::uint32_t seed) : Unit(std::move(name), model, at, heading, seed)
{
    drives_.resize(static_cast<std::size_t>(model_.ship.shafts));
    compartments_.resize(static_cast<std::size_t>(model_.ship.compartments));
    fuel_ = model_.ship.fuel * (0.6 + 0.35 * random());
    advice_.course = motion_.heading;
    level_ = at.alt;
    x_ = at.lat * 111320;
    y_ = at.lon * 111320 * std::cos(at.lat * kDeg);
}

void Vessel::startAt(double speed)
{
    u_ = clamp(speed, 0, model_.ship.maxSpeed);
    for (Drive& d : drives_) d.turning = u_ / model_.ship.maxSpeed, d.boost = d.turning > 0.75 ? 1 : 0;
    motion_.velocity = {u_ * std::cos(motion_.heading), u_ * std::sin(motion_.heading), 0};
}

Reply Vessel::anchor()
{
    if (anchor_ == Anchor::down) return {false, "it lies at anchor already"};
    begin(Task::anchor, "slowing down to anchor");
    wantedSpeed_ = 0;
    return {true, "slowing down to anchor"};
}

double Vessel::available(const Drive& d) const
{
    if (d.broken > 0 || dry_) return 0;
    return model_.ship.cruise.power + model_.ship.boost.power * (d.boost >= 1 ? 1 : 0);
}

void Vessel::step(double seconds, Surroundings& around)
{
    if (lost_) return;
    for (double left = seconds; left > 1e-6; left -= kStep) {
        const double dt = std::min(left, kStep);
        command(dt, around);
        run(dt);
        flood(dt);
        move(dt, around);
        turnTurret(dt);
        if (lost_) {
            motion_.velocity = motion_.acceleration = motion_.rates = {};
            return;
        }
    }
}

// ---- the bridge ----

void Vessel::command(double dt, const Surroundings& around)
{
    if (sinking_ || aground_) {
        order_ = trim_ = 0;
        return;
    }
    // The anchor first: with it down the engines wait.
    if (task_ == Task::anchor) {
        if (anchor_ == Anchor::up && std::hypot(u_, v_) < 0.6) anchor_ = Anchor::lowering, anchorTime_ = kWeighing, phase_ = "letting go the anchor";
    } else if (anchor_ == Anchor::down || anchor_ == Anchor::lowering) {
        anchor_ = Anchor::weighing;
        anchorTime_ = kWeighing;
        say("weighing anchor");
    }
    if (anchor_ == Anchor::lowering || anchor_ == Anchor::weighing) {
        if ((anchorTime_ -= dt) <= 0) {
            const bool down = anchor_ == Anchor::lowering;
            anchor_ = down ? Anchor::down : Anchor::up;
            if (down) anchorAt_ = moved(motion_.position, {0.45 * model_.length * std::cos(motion_.heading), 0.45 * model_.length * std::sin(motion_.heading), 0}), phase_ = "at anchor", say("anchored");
        }
    }
    if (anchor_ != Anchor::up) {
        order_ = trim_ = 0;
        return;
    }

    double course = wantedHeading_, speed = wantedSpeed_, far = 1e9;
    const double length = model_.length;
    if (task_ == Task::route) {
        const GeoPoint& to = route_[next_];
        const Vec3 leg = offsetNed(from_, to), rest = offsetNed(motion_.position, to);
        const double bearing = std::atan2(leg.y, leg.x), left = std::hypot(rest.x, rest.y);
        const bool final = next_ + 1 == route_.size() && !repeat_;
        far = left;
        // Back to the line from where it is, not straight to the point.
        const double long_ = std::hypot(leg.x, leg.y), aside = long_ > 1 ? (-rest.x * -leg.y - rest.y * leg.x) / long_ : 0; // m to starboard of the line
        course = left < 4 * length || long_ < 1 ? std::atan2(rest.y, rest.x) : bearing - std::atan2(aside, std::max(5 * length, 200.0));
        double early = 0.6 * length;
        if (!final) {
            const Vec3 then = offsetNed(to, route_[(next_ + 1) % route_.size()]);
            const double turn = std::abs(wrapPi(std::atan2(then.y, then.x) - bearing));
            early += 0.5 * model_.ship.tacticalDiameter * length * std::tan(std::min(turn, 2.2) / 2) + std::abs(u_) * 8;
        }
        const bool passed = long_ > 1 && rest.x * leg.x + rest.y * leg.y < 0;
        if (left < early || (passed && left < 4 * length + early)) {
            from_ = to;
            if (final) {
                say("arrived at the end of the route");
                begin(Task::hold, "waiting there");
                place_ = to;
            } else {
                next_ = (next_ + 1) % route_.size();
                phase_ = "to point " + std::to_string(next_ + 1) + " of " + std::to_string(route_.size());
                say("passed a point of the route");
            }
        }
        if (final) speed = std::min(speed, 0.6 + left / (18 + 0.35 * length)); // it takes long to stop
    } else if (task_ == Task::hold) {
        const Vec3 rest = offsetNed(motion_.position, place_);
        const double left = std::hypot(rest.x, rest.y), room = std::max(120.0, 1.2 * length);
        far = left;
        if (left < room) phase_ = "waiting there", speed = 0;
        else if (phase_ == "waiting there" && left < 2 * room) speed = 0; // drifting a little is fine
        else phase_ = "going there to stay", course = std::atan2(rest.y, rest.x), speed = std::min(speed, 0.6 + left / (18 + 0.35 * length));
        if (speed == 0) course = motion_.heading;
    } else if (task_ == Task::follow) {
        if (const auto to = station(around)) {
            const Vec3 off = offsetNed(motion_.position, to->at);
            const double slow = 30 + 0.4 * length;
            const Vec3 wanted {to->velocity.x + off.x / slow, to->velocity.y + off.y / slow, 0};
            const bool there = std::hypot(off.x, off.y) < length, still = std::hypot(to->velocity.x, to->velocity.y) < 0.5;
            phase_ = there ? "in place behind " + leader_ : "joining " + leader_;
            if (right_ != 0 && there) phase_ = "in place next to " + leader_;
            speed = still && there ? 0 : std::hypot(wanted.x, wanted.y);
            course = speed > 0.3 ? std::atan2(wanted.y, wanted.x) : motion_.heading;
            // Too far ahead of its place it slows down instead of turning round.
            const double lead = std::atan2(to->velocity.y, to->velocity.x);
            if (!still && std::abs(wrapPi(course - lead)) > 80 * kDeg && std::hypot(off.x, off.y) < 6 * length) course = lead, speed = 0.4 * std::hypot(to->velocity.x, to->velocity.y);
            wantedSpeed_ = std::min(speed, model_.ship.maxSpeed);
        } else {
            say("cannot see " + leader_ + " any more");
            begin(Task::course, "going on alone");
            wantedHeading_ = motion_.heading;
        }
    } else if (task_ == Task::stopped) {
        course = motion_.heading;
        phase_ = std::abs(u_) < 0.3 ? "stopped" : "stopping";
    }
    if (task_ != Task::course) wantedHeading_ = flight::wrap2Pi(course);
    else phase_ = "on its course";

    if (speed > 0.3 && (untilLook_ -= dt) <= 0) {
        untilLook_ = 1.5 + random();
        const std::string whom = advice_.avoiding;
        if (task_ == Task::follow) {
            // It keeps clear of everybody but the one it follows and those on their way with it.
            std::vector<Other> rest;
            std::copy_if(around.others.begin(), around.others.end(), std::back_inserter(rest), [&](const Other& o) { return o.name != leader_; });
            advice_ = keepClear(name_, motion_, length, course, speed, far, rest, around.coast, advice_);
        } else advice_ = keepClear(name_, motion_, length, course, speed, far, around.others, around.coast, advice_);
        if (!advice_.avoiding.empty() && whom != advice_.avoiding) say(advice_.avoiding == "land" ? "turning away from land" : "keeping clear of " + advice_.avoiding);
        avoiding_ = advice_.avoiding;
    } else if (speed <= 0.3) advice_ = {}, avoiding_.clear();
    if (!advice_.avoiding.empty()) {
        course = advice_.course;
        if (advice_.stop) speed = 0;
        else speed = std::min(speed, std::max(3.0, 0.9 * speed));
    }
    telegraph(speed, dt);
    helm(speed > 0.3 ? course : motion_.heading, dt);
}

// A pilot with the gains that suit the ship at this speed.
void Vessel::helm(double course, double)
{
    // On a course over the ground: the wind and turns set it aside.
    const double fast = std::hypot(motion_.velocity.x, motion_.velocity.y);
    const double drift = u_ > 1.5 && fast > 1.5 ? wrapPi(std::atan2(motion_.velocity.y, motion_.velocity.x) - motion_.heading) : 0;
    const double error = wrapPi(course - motion_.heading - (std::abs(r_) < 0.003 ? drift : 0));
    const double speed = std::max(1.0, std::abs(u_)), slow = 2 * model_.length / speed;
    const double gain = 1.35 / kHardOver * (2 / model_.ship.tacticalDiameter) * speed / model_.length;
    const double stiff = 1.3, natural = std::sqrt(stiff * gain / slow), damping = std::max(0.0, (2 * 1.1 * natural * slow - 1) / gain);
    const double most = advice_.avoiding.empty() ? 20 * kDeg : 30 * kDeg;
    rudder_ = clamp(stiff * error - damping * r_, -most, most) * sign(u_ > -0.2 ? 1 : -1);
    thruster_ = std::abs(u_) < 2.5 ? clamp(4 * error - 60 * r_, -1, 1) : 0;
}

void Vessel::telegraph(double speed, double dt)
{
    const double most = model_.ship.maxSpeed, wanted = clamp(speed, 0, most);
    const double error = wanted - u_;
    if (speed <= 0.01) {
        // Astern to take the way off her, then stop.
        trim_ = 0;
        order_ = u_ > 0.4 ? -clamp(0.25 + 0.5 * u_ / most, 0, 0.6) : u_ < -0.3 ? 0.1 : 0;
        return;
    }
    trim_ = clamp(trim_ + 0.004 * error / most * dt * 60, -0.2, 0.35);
    order_ = clamp(wanted / most + trim_ + 0.8 * error / most, error < -1.5 ? -0.2 : 0, 1.05);
}

// ---- the engine rooms ----

void Vessel::run(double dt)
{
    const VesselModel& v = model_.ship;
    const double most = v.cruise.power + v.boost.power, through = u_ / v.maxSpeed;
    double burnt = 0;
    for (std::size_t i = 0; i < drives_.size(); ++i) {
        Drive& d = drives_[i];
        const double turning = std::abs(d.turning), load = most * turning * std::max(0.0, kTorque * turning * turning - kTorqueLost * turning * through * sign(d.turning));
        // The engines for high speed come in when the others are not enough, and stay a while.
        const bool more = v.boost.power > 0 && std::abs(order_) * std::abs(order_) * std::abs(order_) * most > 0.9 * v.cruise.power;
        d.boost = clamp(d.boost + (more && d.broken <= 0 ? dt / (v.boost.turbine ? 25 : 8) : -dt / 60), 0, 1);
        const double can = available(d), order = can > 0 ? order_ : 0;
        const double wanted = (order - d.turning) * sign(order == 0 ? d.turning : order);
        d.power = can > 0 ? clamp(load + 4 * most * wanted, 0.02 * can, can) : 0;
        if (order == 0) d.power = can > 0 ? 0.02 * can : 0;
        // Shafts of ships with variable pitch or a clutch turn round within some seconds.
        const double push = order == 0 || sign(order) != sign(d.turning) ? -d.turning * 1.2 + 0.25 * (order == 0 ? 0 : sign(order)) : sign(order) * (d.power - load) / most / std::max(0.15, turning);
        d.turning = clamp(d.turning + push / kInertia * dt, -0.6, 1.05);
        const double boosted = std::max(0.0, d.power - v.cruise.power);
        burnt += ((d.power - boosted) * v.cruise.consumption + boosted * v.boost.consumption) / 3.6e6 * dt;
    }

    // Electricity: enough generators for what is on, and one in reserve.
    if (blackout_ > 0 && (blackout_ -= dt) <= 0) {
        say("the generators run again");
        troubles_.erase(std::remove_if(troubles_.begin(), troubles_.end(), [](const Trouble& t) { return t.failure == Failure::powerLoss; }), troubles_.end());
    }
    double pumped = 0;
    for (const Compartment& c : compartments_) pumped += c.water > 0 ? 1 : 0;
    demand_ = powered() ? v.load * (0.75 + 0.1 * (lights_ != Lights::off) + 0.05 * std::min(3.0, pumped) + 0.15 * std::abs(rudder_ - wheel_) / kHardOver) + 0.2 * v.thruster * std::abs(thruster_) : 0;
    burnt += demand_ * 0.22 / 3.6e6 * dt;

    if (has(Failure::fuelLeak)) burnt += model_.ship.fuel / 900 * dt;
    fuel_ = std::max(0.0, fuel_ - burnt);
    if (fuel_ <= 0 && !dry_) {
        dry_ = true;
        say("out of fuel, drifting");
    }

    // A fire burns until the crew has it out. The engines of that room are lost.
    for (Trouble& t : troubles_) {
        if (!t.burning) continue;
        Drive& d = drives_[static_cast<std::size_t>(std::max(0, t.engine))];
        d.heat -= dt / 180;
        if (d.heat <= 0) t.burning = false, say("the fire is out");
    }

    // The gear that moves the rudder is slow without the main supply.
    const double rate = v.rudderRate * (powered() ? 1 : 0.4) * dt;
    if (!has(Failure::steeringStuck)) wheel_ = approach(wheel_, clamp(rudder_, -kHardOver, kHardOver), rate);
}

// ---- water inside ----

void Vessel::flood(double dt)
{
    const double volume = model_.ship.displacement / kWater, area = 0.75 * model_.length * model_.beam;
    const double room = 0.8 * model_.length * model_.beam * (model_.ship.draught + 0.6 * model_.ship.freeboard) / static_cast<double>(compartments_.size());
    double inside = 0, ahead = 0, across = 0, pump = powered() ? model_.ship.pumps * dt : 0.2 * model_.ship.pumps * dt;
    for (std::size_t i = 0; i < compartments_.size(); ++i) {
        Compartment& c = compartments_[i];
        if (c.hole > 0) {
            const double deep = std::max(0.3, 0.6 * model_.ship.draught * (1 - c.water / room) + sunk_);
            c.water = std::min(room, c.water + 0.6 * c.hole * std::sqrt(2 * kGravity * deep) * dt);
            if (!sinking_) c.hole = std::max(0.0, c.hole - 0.0016 * model_.length / 300 * dt); // the crew plugs it
        }
        const double out = std::min(c.water, pump);
        c.water -= out;
        pump -= out;
        inside += c.water;
        const double x = (0.5 - (static_cast<double>(i) + 0.5) / static_cast<double>(compartments_.size())) * 0.9 * model_.length; // the first one is at the bow
        ahead += c.water * x;
        across += c.water * c.side * 0.25 * model_.beam;
    }
    if (has(Failure::flooding) && inside < 0.5 && std::all_of(compartments_.begin(), compartments_.end(), [](const Compartment& c) { return c.hole <= 0; })) {
        troubles_.erase(std::remove_if(troubles_.begin(), troubles_.end(), [](const Trouble& t) { return t.failure == Failure::flooding; }), troubles_.end());
        say("the leaks are closed and the water is out");
    }
    const double longStability = 0.07 * model_.length * model_.length / model_.ship.draught;
    const double deeper = inside / area, sideways = clamp(across / (volume * model_.ship.stability), -40 * kDeg, 40 * kDeg);
    if (!sinking_) {
        sunk_ = deeper;
        list_ = approach(list_, sideways, 0.5 * kDeg * dt);
        lean_ = approach(lean_, clamp(-ahead / (volume * longStability), -12 * kDeg, 12 * kDeg), 0.3 * kDeg * dt);
        const double end = deeper + 0.5 * model_.length * std::abs(std::sin(lean_)) * 0.8 + 0.5 * model_.beam * std::abs(std::sin(list_)) * 0.6;
        if (inside > 0 && end > model_.ship.freeboard) {
            sinking_ = true;
            begin(Task::stopped, "sinking");
            say("we are sinking, abandon ship");
        }
        return;
    }
    // She goes down by the end that is full.
    lean_ = approach(lean_, (ahead > 0 ? -1 : 1) * 38 * kDeg, 0.35 * kDeg * dt);
    list_ = approach(list_, sign(list_) * 25 * kDeg, 0.2 * kDeg * dt);
    sunk_ += (0.05 + 0.02 * std::max(0.0, sunk_ - model_.ship.freeboard)) * dt;
    for (Drive& d : drives_) d.broken = 1;
    if (blackout_ <= 0 || blackout_ < 1000) blackout_ = 1e9;
    if (sunk_ > model_.height + 0.4 * model_.length) {
        lost_ = true;
        say("has sunk");
    }
}

// ---- the hull ----

void Vessel::move(double dt, Surroundings& around)
{
    const VesselModel& m = model_.ship;
    const double length = model_.length, mass = m.displacement, most = m.maxSpeed, share = 1 / static_cast<double>(drives_.size());
    const double full = (m.cruise.power + m.boost.power) * static_cast<double>(drives_.size()) * 0.62 / most; // N of thrust at full speed

    double thrust = 0, wash = 0, lopsided = 0;
    for (std::size_t i = 0; i < drives_.size(); ++i) {
        const double n = drives_[i].turning, t = (kPull * n * std::abs(n) - kPullLost * std::abs(n) * u_ / most) * (n < 0 ? 0.7 : 1);
        thrust += share * t;
        wash += share * std::max(0.0, n);
        if (drives_.size() > 1) lopsided += share * t * (static_cast<double>(i) < 0.5 * static_cast<double>(drives_.size()) ? 1 : -1); // the first shafts are to port
    }

    const Vec3& wind = around.sea.wind();
    const double c = std::cos(motion_.heading), s = std::sin(motion_.heading);
    const double windAhead = wind.x * c + wind.y * s, windAcross = wind.y * c - wind.x * s;

    // Ahead: what the propellers give, less the water that is pushed aside. That grows fast near the highest speed, and with every turn.
    const double part = u_ / most, circle = r_ * length / std::max(1.0, std::abs(u_)), waves = 0.02 * around.sea.waveHeight() / std::max(1.0, 0.05 * length);
    const double resistance = part * std::abs(part) * (0.72 + 0.28 * std::pow(part, 4)) * (1 + 9 * std::min(0.6, circle * circle)) + waves * sign(u_) * std::min(1.0, std::abs(u_));
    const double dragOfWreck = 1 + 0.3 * sunk_ / std::max(0.5, m.freeboard);
    double ahead = full * (thrust - resistance * dragOfWreck) + 0.5 * 1.2 * 0.6 * model_.beam * m.freeboard * 1.5 * windAhead * std::abs(windAhead);
    u_ += ahead / (1.07 * mass) * dt;

    // Turning: a rudder works with the water that flows past it, which the propellers make faster.
    const double flow = u_ >= 0 ? std::sqrt(u_ * u_ + 0.5 * wash * wash * most * most * (1 - std::min(1.0, part))) : u_;
    const double x = clamp((wheel_ + lopsided * 4 * kDeg) / kHardOver, -1, 1);
    double wanted = 2 / m.tacticalDiameter * (1.35 * x - 0.35 * x * x * x) * flow / length;
    if (m.thruster > 0 && powered()) wanted += thruster_ * std::sqrt(m.thruster / mass) * 0.35 / std::sqrt(length) * std::max(0.0, 1 - std::abs(u_) / 3.5);
    const double lag = 1.6 * length / std::max(1.2, std::abs(u_));
    r_ += (wanted - r_) / lag * dt;

    // Sideways: outward in a turn, and with the wind.
    const double leeway = 0.02 * windAcross * std::min(2.5, (m.freeboard + 1) / m.draught);
    const double outward = -0.36 * r_ * length;
    v_ += (outward + leeway - v_) / std::max(4.0, 0.4 * lag) * dt;

    if (anchor_ == Anchor::down) {
        // The chain pulls at the bow, which comes to look into the wind.
        const Vec3 to = offsetNed(motion_.position, anchorAt_);
        const double away = std::hypot(to.x, to.y), bearing = away > 5 ? std::atan2(to.y, to.x) : std::atan2(-wind.y, -wind.x);
        const double pull = clamp((away - kChain - 0.5 * length) / 40, 0, 1);
        u_ += (0.6 * pull * std::cos(wrapPi(bearing - motion_.heading)) - 0.3 * u_ + 0.002 * windAhead) * 0.05 * dt;
        v_ += (0.6 * pull * std::sin(wrapPi(bearing - motion_.heading)) - 0.3 * v_) * 0.05 * dt;
        r_ += (clamp(wrapPi(bearing - motion_.heading) * 0.01, -0.004, 0.004) - r_) * 0.1 * dt;
    }

    // The land: by the ground that Iris knows, or else by the coasts.
    const GeoPoint bow = moved(motion_.position, {0.45 * length * c, 0.45 * length * s, 0});
    // Often near the coast. Out at sea only for the level of the water.
    if ((untilSound_ -= dt) <= 0) {
        untilSound_ = around.coast.away(bow, 3000) < 3000 || around.coast.empty() ? clamp(8 / std::max(0.1, std::abs(u_)), 0.5, 10) : 10 + 5 * random();
        around.ground.need(motion_.position, 1);
        around.ground.need(bow, 2);
    }
    const Soil below = around.ground.soil(bow);
    const std::optional<double> height = around.ground.height(bow);
    const bool land = below != Soil::unknown ? below != Soil::water && height && levelKnown_ && *height > level_ + 0.5
                                             : around.coast.land(bow) && !around.coast.navigable(bow);
    if (land && !aground_ && !sinking_) {
        aground_ = true;
        begin(Task::stopped, "aground");
        say("we have run aground");
    }
    if (aground_) {
        u_ -= u_ * std::min(1.0, 0.8 * dt);
        v_ -= v_ * std::min(1.0, 0.8 * dt);
        r_ -= r_ * std::min(1.0, 0.8 * dt);
    }

    // Up and down with the waves. A hull rolls like a pendulum of its own time, and the waves push it.
    const double heading = flight::wrap2Pi(motion_.heading + r_ * dt);
    const Sea::Push push = around.sea.push(x_, y_, heading, length, model_.beam);
    const double natural = 2 * kPi / m.rollPeriod, fins = m.fins && powered() ? std::min(1.0, std::abs(u_) / 8) : 0;
    const double lean = clamp(-u_ * r_ * (0.5 * m.draught + 0.45 * m.freeboard) / (kGravity * m.stability), -25 * kDeg, 25 * kDeg); // outward in a turn
    const double blown = clamp(0.5 * 1.2 * windAcross * std::abs(windAcross) * length * m.freeboard * 1.2 * m.freeboard * (m.sails ? 25 : 1) / (mass * kGravity * m.stability), -20 * kDeg, 20 * kDeg);
    const double damp = 0.07 + 0.25 * fins;
    rollRate_ += (natural * natural * (push.slope * (1 - 0.6 * fins) + lean + blown + list_ - roll_) - 2 * damp * natural * rollRate_) * dt;
    const double roll = roll_ + rollRate_ * dt;
    const double follow = std::min(1.0, dt / 0.4), pitch = pitch_ + (push.pitch + lean_ - pitch_) * follow, heave = heave_ + (push.heave - heave_) * follow;

    // The level of the water, as soon as somebody knows it. Later news only move it gently.
    if (const auto level = around.ground.sea(motion_.position)) {
        level_ = levelKnown_ ? approach(level_, *level, 0.3 * dt) : *level;
        levelKnown_ = true;
    }

    Motion now = motion_;
    const double ch = std::cos(heading), sh = std::sin(heading), before = -(motion_.position.alt - level_);
    const double down = -(heave - sunk_);
    now.velocity = {u_ * ch - v_ * sh, u_ * sh + v_ * ch, clamp((down - before) / dt, -5, 5)};
    now.position = moved(motion_.position, {now.velocity.x * dt, now.velocity.y * dt, 0});
    now.position.alt = level_ - down;
    x_ += now.velocity.x * dt;
    y_ += now.velocity.y * dt;
    const double some = std::min(1.0, dt / 0.3);
    now.acceleration = motion_.acceleration + ((now.velocity - motion_.velocity) * (1 / dt) - motion_.acceleration) * some;
    const double rollRate = (roll - roll_) / dt, pitchRate = (pitch - pitch_) / dt;
    now.rates = {rollRate - r_ * std::sin(pitch), pitchRate * std::cos(roll) + r_ * std::sin(roll) * std::cos(pitch), r_ * std::cos(roll) * std::cos(pitch) - pitchRate * std::sin(roll)};
    roll_ = roll;
    pitch_ = pitch;
    heave_ = heave;
    now.heading = heading;
    now.pitch = pitch;
    now.roll = roll;
    motion_ = now;
}

// ---- damage ----

Reply Vessel::fail(Failure failure, int engine)
{
    if (sinking_) return {false, "she is sinking already"};
    const int count = static_cast<int>(drives_.size());
    if (failure == Failure::engineFailure || failure == Failure::engineFire) {
        if (engine < 0)
            for (engine = 0; engine < count - 1 && drives_[static_cast<std::size_t>(engine)].broken > 0;) ++engine;
        if (engine >= count) return {false, "it has only " + std::to_string(count) + (count == 1 ? " shaft" : " shafts")};
        Drive& d = drives_[static_cast<std::size_t>(engine)];
        const bool fire = failure == Failure::engineFire;
        if (find(failure, engine)) return {false, "that has happened already"};
        d.broken = 1;
        if (fire) d.heat = 1;
        troubles_.push_back({failure, engine, fire});
        say(fire ? "fire in the engine room" : "an engine has failed");
        return {true, fire ? "it is on fire" : "it has failed"};
    }
    if (failure == Failure::flooding) {
        Compartment& c = compartments_[static_cast<std::size_t>(random() * static_cast<double>(compartments_.size())) % compartments_.size()];
        c.hole += 0.0016 * model_.length * (1 + random());
        c.side = random() < 0.5 ? -1 : 1;
        if (!has(failure)) troubles_.push_back({failure});
        say("we are taking water");
        return {true, "there is a hole in the hull"};
    }
    if (has(failure)) return {false, "that has happened already"};
    switch (failure) {
    case Failure::fuelLeak: say("we are losing fuel"); break;
    case Failure::steeringStuck: say("the rudder is stuck"); break;
    case Failure::powerLoss:
        blackout_ = 90;
        say("blackout, starting the generators again");
        break;
    default: return {false, "that cannot happen to a ship"};
    }
    troubles_.push_back({failure});
    return {true, "it has happened"};
}

Reply Vessel::repair()
{
    if (sinking_) return {false, "she is beyond help"};
    troubles_.clear();
    for (Drive& d : drives_) d.broken = d.heat = 0;
    for (Compartment& c : compartments_) c = {};
    blackout_ = 0;
    fuel_ = std::max(fuel_, 0.8 * model_.ship.fuel);
    dry_ = aground_ = false;
    return {true, "everything works again"};
}

double Vessel::damage() const
{
    if (lost_ || sinking_) return 1;
    const double water = sunk_ / std::max(0.5, model_.ship.freeboard);
    double sum = std::min(0.8, water) + (aground_ ? 0.3 : 0);
    for (const Trouble& t : troubles_) sum += t.burning ? 0.4 : t.failure == Failure::engineFire ? 0.2 : 0;
    return std::min(0.95, sum);
}

std::vector<surface::Shaft> Vessel::shafts() const
{
    std::vector<surface::Shaft> list;
    const double most = model_.ship.cruise.power + model_.ship.boost.power;
    for (const Drive& d : drives_) list.push_back({d.power / most, d.turning * model_.ship.shaftSpeed * 60, available(d) > 0});
    return list;
}

std::vector<Gauge> Vessel::gauges() const
{
    const VesselModel& m = model_.ship;
    std::vector<Gauge> list;
    const char* sides[] = {"port", "starboard", "third", "fourth"};
    for (std::size_t i = 0; i < drives_.size(); ++i) {
        const Drive& d = drives_[i];
        const std::string which = drives_.size() == 1 ? "" : std::string(", ") + sides[i];
        const Level level = d.heat > 0 ? Level::alarm : d.broken > 0 ? Level::warning : available(d) <= 0 ? Level::off : Level::good;
        list.push_back({"Propulsion", "Shaft" + which, std::round(d.turning * m.shaftSpeed * 60), "rpm", level});
        list.push_back({"Propulsion", "Engines" + which, std::round(d.power / 1e5) / 10, "MW", level});
        if (m.boost.power > 0) list.push_back({"Propulsion", "Gas turbine" + which, std::round(100 * d.boost), "%", d.broken > 0 ? Level::warning : d.boost > 0 ? Level::good : Level::off});
    }
    const double left = 100 * fuel_ / m.fuel;
    list.push_back({"Propulsion", "Fuel", std::round(fuel_ / 100) / 10, "t", left < 5 ? Level::alarm : left < 20 || has(Failure::fuelLeak) ? Level::warning : Level::good});
    list.push_back({"Steering", "Rudder", std::round(wheel_ / kDeg), "°", has(Failure::steeringStuck) ? Level::alarm : Level::good});
    if (m.thruster > 0) list.push_back({"Steering", "Bow thruster", std::round(100 * thruster_ * (powered() && anchor_ == Anchor::up && std::abs(u_) < 3.5 ? 1 : 0)), "%", powered() ? Level::good : Level::off});
    if (m.fins) list.push_back({"Steering", "Stabilisers", std::round(100 * std::min(1.0, std::abs(u_) / 8) * (powered() ? 1 : 0)), "%", powered() ? Level::good : Level::off});
    const double running = demand_ > 0 ? std::min<double>(m.generators, std::ceil(1.2 * demand_ / m.generatorPower)) : 0;
    list.push_back({"Electricity", "Generators", running, "of " + std::to_string(m.generators), powered() ? Level::good : Level::alarm});
    list.push_back({"Electricity", "Load", std::round(demand_ / 1000), "kW", powered() ? Level::good : Level::alarm});
    double inside = 0;
    int flooded = 0;
    for (const Compartment& c : compartments_) inside += c.water, flooded += c.water > 0.5 ? 1 : 0;
    list.push_back({"Hull", "Water inside", std::round(inside), "m³", sinking_ ? Level::alarm : flooded ? Level::warning : Level::good});
    list.push_back({"Hull", "Flooded compartments", static_cast<double>(flooded), "of " + std::to_string(m.compartments), sinking_ ? Level::alarm : flooded ? Level::warning : Level::good});
    list.push_back({"Hull", "Draught", std::round(10 * (m.draught + sunk_)) / 10, "m", aground_ ? Level::alarm : Level::good});
    list.push_back({"Hull", "List", std::round(10 * list_ / kDeg) / 10, "°", std::abs(list_) > 5 * kDeg ? Level::warning : Level::good});
    double heat = 0;
    for (const Drive& d : drives_) heat = std::max(heat, d.heat);
    list.push_back({"Hull", "Fire", std::round(100 * std::max(0.0, heat)), "%", heat > 0 ? Level::alarm : Level::good});
    return list;
}

} // namespace surface
