// Taking off and landing. The aircraft rolls on the wheels that JSBSim gives it: here is only what the pilot does with stick, pedals,
// throttle and brakes.
#include "pilot_tools.h"

#include <algorithm>
#include <utility>

namespace flight {

namespace {

constexpr double kGlide = 3 * kDeg;     // slope of the final approach
constexpr double kClean = 200;          // m above the runway where a take-off is over
constexpr double kMostTailwind = 10 * kKnot, kMostCrosswind = 25 * kKnot;
constexpr double kBraking = 2.8;        // m/s^2
constexpr double kStickBack = 1;
constexpr double kFlare = 3.2;            // s, that long before the ground it begins to round out
constexpr double kCrab = 4 * kDeg;         // the nose may point so far aside when the wheels touch
constexpr double kHard = 5;                 // m/s, too fast down close to the ground
constexpr int kMostAttempts = 3;

// Where the approach path meets the runway, m behind the place where touching down begins.
double aim(const Model& m) { return clamp(4 * m.approachSpeed, 100, 300); }
// How high above the runway the glide path begins, and how far before it that is.
double gateHeight(const Model& m) { return clamp(6 * m.approachSpeed, 200, 450); }
double gateAway(const Model& m) { return gateHeight(m) / std::tan(kGlide); }
// Level flight before that, to slow down in.
double runIn(const Model& m) { return 70 * m.approachSpeed; }

// How much more runway it takes in thinner air, and with this wind from ahead.
double stretch(double altitude, double headwind, double speed)
{
    return std::exp(2.1 * std::max(0.0, altitude) / 9500) * std::pow(1 - clamp(headwind / speed, -0.5, 0.6), 2);
}

Vec3 windOf(const State& s) { return s.wind; }

// Holds the wings level on the ground, with the stick towards the wind before that lifts a wing.
double intoWind(const State& s)
{
    const double aside = dot(s.velocity - s.airVelocity, rightOf(s.forward)); // the wind it feels
    return clamp(-1.2 * aside / std::max(20.0, s.airspeed) - 4 * s.roll - 0.8 * s.rates.x, -1, 1);
}

} // namespace

Start onFinal(const Model& model, const Runway& runway)
{
    const double away = gateAway(model) + 1.2 * runIn(model);
    Start start;
    start.position = runway.at(-away);
    start.position.alt = runway.height(0) + gateHeight(model);
    start.heading = runway.heading();
    start.toLand = true;
    start.calibrated = std::max(1.3 * model.approachSpeed, 1.2 * model.minSpeed);
    return start;
}

// ---------------------------------------------------------------------------------------------------- commands

void Pilot::lineUp(const State& s, const Runway& runway)
{
    last_ = s;
    altitude_ = s.position.alt;
    speed_ = model_.cruiseSpeed;
    Departure d;
    d.runway = runway;
    become(std::move(d));
}

bool Pilot::onGround() const
{
    if (const auto* d = std::get_if<Departure>(&task_)) return d->stage != Departure::Stage::climbing;
    if (const auto* w = std::get_if<DeckWork>(&task_)) return w->stage < DeckWork::Stage::away || w->stage >= DeckWork::Stage::stopping;
    const auto* a = std::get_if<Arrival>(&task_);
    return a && a->stage == Arrival::Stage::rollingOut;
}

const Runway* Pilot::runway() const
{
    if (const auto* d = std::get_if<Departure>(&task_)) return &d->runway;
    const auto* a = std::get_if<Arrival>(&task_);
    return a ? &a->runway : nullptr;
}

void Pilot::correct(const Runway& runway)
{
    if (auto* d = std::get_if<Departure>(&task_)) d->runway = runway;
    else if (auto* a = std::get_if<Arrival>(&task_)) a->runway = runway;
}

Reply Pilot::order(const std::function<Reply(Pilot&)>& command)
{
    if (auto* d = std::get_if<Departure>(&task_)) {
        if (d->stage == Departure::Stage::standing) return {false, "it stands on runway " + d->runway.label() + " and has to take off first"};
        d->next = command;
        return {true, "understood, after the take-off"};
    }
    if (auto* w = std::get_if<DeckWork>(&task_); w && onGround()) {
        if (w->stage >= DeckWork::Stage::stopping) return {false, "it is still rolling on the deck of " + w->ship->name()};
        if (w->stage == DeckWork::Stage::standing) return {false, "it stands on the deck of " + w->ship->name() + " and has to take off first"};
        w->then = command;
        return {true, "understood, after the take-off"};
    }
    const auto* a = std::get_if<Arrival>(&task_);
    if (a && a->stage >= Arrival::Stage::flaring) return {false, "it is just touching down on runway " + a->runway.label()};
    return command(*this);
}

Reply Pilot::takeOff(double altitude)
{
    if (auto* w = std::get_if<DeckWork>(&task_); w && onGround()) {
        if (w->stage != DeckWork::Stage::standing) return {false, w->stage < DeckWork::Stage::away ? "it is taking off already" : "it still rolls out"};
        if (powerless_) return {false, "no engine runs"};
        const double deck = w->ship->steadyHeight();
        if (altitude > model_.ceiling || altitude < deck + 1.5 * kClean)
            return {false, text("after the take-off it can climb to between %.0f and %.0f ft", feet(deck + 1.5 * kClean), feet(model_.ceiling))};
        if (w->catapult == 0) w->catapult = 1;
        w->altitude = altitude;
        w->stage = w->there ? DeckWork::Stage::spreading : DeckWork::Stage::taxiing;
        w->stageTime = 0;
        w->way.clear();
        return {true, text("taking off from catapult %d, then climbing to %.0f ft", w->catapult, feet(altitude))};
    }
    auto* d = std::get_if<Departure>(&task_);
    if (!d) return {false, onGround() ? "it still rolls out" : "it is in the air already"};
    if (d->stage != Departure::Stage::standing) return {false, "it is taking off already"};
    if (powerless_) return {false, "no engine runs"};
    if (altitude > model_.ceiling)
        return {false, text("%.0f ft is above the ceiling of this aircraft, %.0f ft", feet(altitude), feet(model_.ceiling))};
    const double ground = d->runway.end.alt, lowest = ground + 1.5 * kClean;
    if (altitude < lowest) return {false, text("after the take-off it climbs to at least %.0f ft here", feet(lowest))};
    const double headwind = -dot(windOf(last_), towardsCourse(d->runway.heading()));
    const double needs = model_.takeOffRun * stretch(ground, headwind, model_.rotateSpeed), left = d->runway.length() - d->runway.local(last_.position).x;
    if (headwind < -kMostTailwind) return {false, text("%.0f kt of wind from behind are too much to take off here", knots(-headwind))};
    if (left < 1.15 * needs) return {false, text("%.0f m of runway are left, and it needs %.0f", left, 1.15 * needs)};
    d->altitude = altitude;
    d->stage = Departure::Stage::waiting;
    d->stageTime = 0;
    return {true, text("taking off from runway %s, then climbing to %.0f ft", d->runway.name.c_str(), feet(altitude))};
}

Reply Pilot::land(const Runway& runway, bool touchAndGo)
{
    if (onGround()) return {false, "it is on the ground already"};
    if (powerless_ || model_.glider) return {false, "without an engine it cannot reach a runway that somebody chooses"};
    if (towSpeed_ > 0 || onRope()) return {false, "not with a glider on the rope"};
    if (model_.approachSpeed <= 0) return {false, "this aircraft cannot land on a runway"};
    if (!runway.plausible()) return {false, "that runway cannot be used"};
    const double away = distance(last_.position, runway.start);
    if (away > 500000) return {false, text("runway %s is %.0f km away: too far", runway.label().c_str(), away / 1000)};
    const Vec3 along = towardsCourse(runway.heading()), wind = windOf(last_);
    const double headwind = -dot(wind, along), crosswind = std::abs(dot(wind, rightOf(along)));
    // The wind up here only says what the wind down there is when that is near.
    if (away < 60000) {
        if (headwind < -kMostTailwind) return {false, text("%.0f kt of wind from behind are too much: take the other direction", knots(-headwind))};
        if (crosswind > kMostCrosswind) return {false, text("%.0f kt of wind from the side are too much for that runway", knots(crosswind))};
    }
    const double needs = model_.landingRun * stretch(runway.start.alt, away < 60000 ? headwind : 0, model_.approachSpeed), there = runway.length() - runway.displaced;
    if (there < 1.1 * needs) return {false, text("runway %s has %.0f m, and it needs %.0f", runway.label().c_str(), there, 1.1 * needs)};
    Arrival a;
    a.runway = runway;
    a.touchAndGo = touchAndGo;
    become(std::move(a));
    return {true, text("%s runway %s", touchAndGo ? "touch-and-go on" : "landing on", runway.label().c_str())};
}

// ---------------------------------------------------------------------------------------------------- flying

double Pilot::pedalsAlong(const State& s, const Runway& runway, const Vec3& at)
{
    const double v = std::max(5.0, norm(flat(s.velocity)));
    const double aside = dot(s.velocity, rightOf(towardsCourse(runway.heading()))); // m/s
    const double wanted = runway.heading() - std::atan2(at.y + 2.0 * aside, 20 + 1.6 * v);
    const double error = wrapPi(wanted - s.heading);
    // What wind from the side takes, all the time.
    pedals_ = v < 8 ? 0 : clamp(pedals_ + 0.6 * error * Airframe::kStep, -0.8, 0.8);
    return clamp(4.0 * error - 3.0 * s.rates.z + pedals_, -1, 1);
}

std::string Pilot::blocks(const Runway& runway, const std::vector<Traffic>& traffic, const std::string& ownId)
{
    for (const Traffic& t : traffic) {
        if (t.id == ownId || std::abs(t.position.lat - runway.start.lat) > 0.1) continue;
        const Vec3 at = runway.local(t.position);
        if (runway.holds(at) && at.z < 60) return t.id;
    }
    return {};
}

Demand Pilot::flyDeparture(const State& s, Departure& t, const std::vector<Traffic>& traffic, const std::string& ownId, const Autopilot& ap, double dt)
{
    using Stage = Departure::Stage;
    const Vec3 at = t.runway.local(s.position);
    const double height = at.z - s.wheelsBelow, heading = t.runway.heading();
    const auto next = [&](Stage stage) { t.stage = stage, t.stageTime = 0; };
    t.stageTime += dt;
    altitude_ = std::max(t.altitude, s.position.alt);

    Demand d;
    d.gearDown = true;
    d.airspeed = 0;
    d.throttle = 0;
    d.pedals = pedalsAlong(s, t.runway, at);
    d.aside = intoWind(s);
    d.rolling = true;
    // Stick in the middle, or back while nothing blows over the tail yet, and the wings held level.
    d.hands = Controls{};

    switch (t.stage) {
    case Stage::standing:
        phase_ = s.airspeed > 1 && norm(s.velocity) > 1 ? "stopping" : "ready";
        d.wheelBrakes = 1;
        return d;

    case Stage::waiting: {
        // Not into somebody ahead, nor in front of somebody who is about to land.
        std::string other;
        for (const Traffic& o : traffic) {
            if (o.id == ownId || std::abs(o.position.lat - t.runway.start.lat) > 0.2) continue;
            const Vec3 there = t.runway.local(o.position);
            const bool ahead = there.x > at.x && t.runway.holds(there) && there.z < 60;
            const bool landing = there.x <= at.x && there.x > -6000 && std::abs(there.y) < 400 && there.z < 450 && there.z > 5 &&
                                 dot(o.velocity, towardsCourse(heading)) > 20 && o.velocity.z > 0.5;
            if (ahead || landing) other = o.id;
        }
        const std::string phase = other.empty() ? "ready" : "waiting for " + other;
        if (!other.empty() && phase != phase_) say(phase);
        phase_ = phase;
        d.wheelBrakes = 1;
        d.flaps = model_.takeOffFlaps;
        // The flaps need a moment.
        if (other.empty() && t.stageTime > 1 + model_.takeOffFlaps / 0.2) {
            say("rolling, runway " + t.runway.name);
            t.from = at.x;
            next(Stage::rolling);
        }
        return d;
    }

    case Stage::rolling:
        phase_ = text("rolling, %.0f kt", knots(s.calibrated > 5 ? s.calibrated : 0));
        if (powerless_) {
            say("no power, stopping");
            next(Stage::standing);
            return d;
        }
        d.flaps = model_.takeOffFlaps;
        d.throttle = 1;
        if (s.calibrated > model_.rotateSpeed) next(Stage::rotating);
        return d;

    case Stage::rotating: {
        phase_ = "lifting off";
        d.flaps = model_.takeOffFlaps;
        d.throttle = 1;
        d.hands.reset();
        d.rolling = s.onWheels;
        if (!s.onWheels) d.aside.reset();
        d.maxRollRate = 0.3 * model_.rollRate;
        d.pitchRate = clamp(1.2 * (model_.takeOffPitch - s.pitch), -0.05, 0.06);
        if (!s.onWheels && height > 3) {
            say(text("airborne after %.0f m", at.x - t.from));
            climb_ = speedChange_ = 0;
            next(Stage::climbing);
        }
        return d;
    }

    case Stage::climbing: break;
    }

    phase_ = "climbing out";
    if (powerless_) {
        become(Cruise{heading, Side::shortest});
        return cruise(s, ap, {0, 0}, dt);
    }
    const Sideways straight = followLine(s, t.runway.start, heading);
    if (height > kClean && s.calibrated > 1.08 * model_.minSpeed) {
        const auto then = std::move(t.next);
        const double altitude = t.altitude;
        speed_ = model_.cruiseSpeed;
        become(Cruise{heading, Side::shortest});
        altitude_ = altitude;
        if (then)
            if (const Reply reply = then(*this); !reply.accepted) say("not possible: " + reply.message);
        return cruise(s, ap, {0, 0}, dt);
    }
    Demand up = onSpeed(s, ap, tasFor(s, 1.25 * model_.minSpeed), 0.035, 0.3, {straight.acceleration, 0.35}, dt);
    up.throttle = 1;
    up.gearDown = height < 15;
    up.flaps = s.calibrated < model_.minSpeed ? model_.takeOffFlaps : 0;
    return up;
}

Demand Pilot::descend(const State& s, const Autopilot& ap, double sink, double airspeed, Sideways turn, double firm, double dt)
{
    const Vec3 path = pathOf(s);
    const double gamma = climbAngle(path), wanted = -std::asin(clamp(sink / s.airspeed, -0.3, 0.3));
    const double pull = clamp(firm * s.airspeed * (wanted - gamma), -0.35 * kGravity, 0.4 * firm * kGravity);
    climb_ = approach(climb_, pull, 1.2 * firm * kGravity * dt);
    const double carry = kGravity * std::cos(gamma) + climb_;
    const double load = std::max(1.02, 0.9 * ap.availableLoad(s));
    const double most = carry * std::tan(std::min(turn.bank, std::acos(clamp(carry / kGravity / load, 0.0, 1.0))));
    Demand d;
    d.lift = rightOf(path) * clamp(turn.acceleration, -most, most) + upOf(path) * carry;
    d.maxRollRate = std::max(0.2, 0.4 * model_.rollRate);
    d.loadOnset = 1;
    d.airspeed = airspeed;
    d.gearDown = true;
    d.flaps = model_.landingFlaps;
    return d;
}

Demand Pilot::goAround(const State& s, Arrival& t, const std::string& why, const Autopilot& ap, double dt)
{
    say("going around: " + why);
    Arrival again;
    again.runway = t.runway;
    again.touchAndGo = t.touchAndGo;
    again.attempts = t.attempts + 1;
    // First straight up from the runway, as after a take-off; then once more, unless it does not get any better.
    Departure d;
    d.runway = t.runway;
    d.stage = Departure::Stage::climbing;
    d.altitude = t.runway.start.alt + gateHeight(model_) + 100;
    if (again.attempts < kMostAttempts) d.next = [again](Pilot& p) { p.become(again); return Reply{}; };
    else say("I give up on this runway");
    become(std::move(d));
    climb_ = std::max(0.0, climb_);
    Demand up = onSpeed(s, ap, tasFor(s, 1.25 * model_.minSpeed), 0.035, 0.3, {0, 0.35}, dt);
    up.throttle = 1;
    up.gearDown = true;
    up.flaps = model_.takeOffFlaps;
    return up;
}

Demand Pilot::flyArrival(const State& s, Arrival& t, const std::vector<Traffic>& traffic, const std::string& ownId, const Autopilot& ap, double dt)
{
    using Stage = Arrival::Stage;
    const Vec3 at = t.runway.local(s.position); // from the beginning of the runway
    const double heading = t.runway.heading(), touch = t.runway.displaced + aim(model_);
    const double height = at.z - s.wheelsBelow;
    const double before = touch - at.x;              // m left to where the glide path ends
    const double glide = before * std::tan(kGlide);  // height of the glide path here
    const double off = wrapPi(course(s.velocity) - heading);
    const double gate = gateAway(model_), top = t.runway.height(0) + gateHeight(model_);
    const auto next = [&](Stage stage) { t.stage = stage, t.stageTime = 0; };
    t.stageTime += dt;
    // Some more speed against the wind, for what it loses close to the ground.
    const double headwind = std::max(0.0, -dot(windOf(s), towardsCourse(heading)));
    const double approach = model_.approachSpeed + std::min(0.4 * headwind, 5.0);
    const double brisk = std::max(1.3 * approach, 1.2 * model_.minSpeed);

    switch (t.stage) {
    case Stage::joining: {
        speed_ = std::min(speed_, model_.maxSpeed);
        const double radius = 1.4 * turnRadius(tasFor(s, brisk), std::min(model_.bank, 0.52));
        if (t.side == 0) t.side = at.y >= 0 ? 1 : -1;
        const double start = -gate - runIn(model_);  // where the circle touches the line of the approach
        const GeoPoint line = t.runway.at(0);
        const Vec3 along = towardsCourse(heading);
        const GeoPoint middle = moved(line, along * start + rightOf(along) * (t.side * radius));
        const double away = distance(s.position, middle);
        // Straight in, if it comes from there anyway.
        const double left = -gate - at.x;
        const bool straightIn = left > 0.4 * runIn(model_) && std::abs(at.y) < 0.25 * left && std::abs(off) < 0.6 && height < glide + 60;
        const bool turned = std::abs(off) < 0.3 && std::abs(at.y) < 0.35 * radius && std::abs(at.x - start) < 0.7 * radius &&
                            s.position.alt < top + 120 && s.calibrated < 1.12 * brisk;
        if (straightIn || turned) {
            say("on final for runway " + t.runway.name);
            next(Stage::intercepting);
            break;
        }
        // Down and slow in time, not at once.
        const double soon = std::max(0.0, away - radius);
        const double keepSpeed = model_.cruiseSpeed;
        speed_ = soon < 60 * norm(s.velocity) ? brisk : keepSpeed;
        const double down = std::max(0.0, s.position.alt - top);
        if (down > 0 ? soon < 1.5 * down / model_.sinkRate * norm(s.velocity) + 4 * radius : soon < 10 * radius) altitude_ = top;
        else altitude_ = std::max(s.position.alt, top);
        phase_ = away > 1.5 * radius ? text("%.0f km from the approach", away / 1000) : s.position.alt > top + 120 ? "circling down beside the approach" : "turning onto the approach";
        Demand d = cruise(s, ap, flyOrbit(s, Orbit{middle, radius, t.side > 0}), dt);
        return d;
    }

    case Stage::intercepting: {
        phase_ = text("final, %.1f km to go", before / 1000);
        const bool near = -at.x < gate + 0.6 * runIn(model_);
        speed_ = near ? std::max(approach, 1.02 * model_.minSpeed) : brisk;
        // Level until the glide path comes down to it.
        altitude_ = top;
        if (height > glide - 3 * std::max(1.0, s.velocity.z)) {
            if (height > glide + 0.35 * std::max(glide, 100.0) || std::abs(off) > 0.5) return goAround(s, t, "too high", ap, dt);
            next(Stage::descending);
            climb_ = 0;
        }
        const Sideways line = followLine(s, t.runway.start, heading, 9);
        // Slow and with everything out it holds the height as it will hold the glide path.
        Demand d = near ? descend(s, ap, clamp(0.08 * (s.position.alt - top), -0.4 * model_.climbRate, 4), tasFor(s, speed_), line, 0.9, dt) : cruise(s, ap, line, dt);
        d.flaps = (near ? 0.6 : 0.4) * model_.landingFlaps;
        d.gearDown = near;
        return d;
    }
    default: break;
    }

    const double ground = std::max(10.0, norm(flat(s.velocity)));
    if (t.stage == Stage::intercepting) return cruise(s, ap, followLine(s, t.runway.start, heading, 9), dt);

    if (t.stage == Stage::descending) {
        phase_ = text("final, %.1f km to go, %.0f ft above the runway", std::max(0.0, before) / 1000, feet(height));
        altitude_ = s.position.alt;
        speed_ = approach;
        const double steady = ground * std::tan(kGlide);
        const double sink = clamp(steady + 0.15 * (height - glide), 0.2 * steady, 1.6 * steady);
        if (height < 90) {
            if (const std::string other = blocks(t.runway, traffic, ownId); !other.empty()) return goAround(s, t, other + " is on the runway", ap, dt);
            if (height < 45 && height > 30 && (std::abs(at.y) > 0.35 * t.runway.width + 5 || std::abs(off) > 0.12 || std::abs(height - glide) > 15))
                return goAround(s, t, "not lined up", ap, dt);
        }
        Demand d = descend(s, ap, sink, tasFor(s, approach), followLine(s, t.runway.start, heading, height > 100 ? 7 : 5), 0.9, dt);
        d.airspeed = std::max(d.airspeed, s.airspeed - 8);
        // Rough air may throw it down.
        if (height < 40 && height > 15 && (s.velocity.z > 2 * steady || s.velocity.z > kHard + 1 || std::abs(s.roll) > 0.3)) return goAround(s, t, "too rough", ap, dt);
        if (height < kFlare * std::max(0.5, s.velocity.z) + 1.5) {
            t.sink = std::max(0.8, s.velocity.z);
            next(Stage::flaring);
        }
        return d;
    }

    if (t.stage == Stage::flaring) {
        phase_ = "flaring";
        const double from = kFlare * t.sink + 1.5, part = clamp(height / from, 0, 1);
        const double sink = 0.5 + (t.sink - 0.5) * part;
        Demand d = descend(s, ap, sink, tasFor(s, approach), followLine(s, t.runway.start, heading, 5), 1.6, dt);
        // The power goes, and the nose turns from the wind to the runway.
        d.throttle = part < 0.45 ? 0 : clamp(s.engines.empty() ? 0 : s.engines[0].throttle, 0, 1);
        // Late and not all the way, or the wind carries it off the middle. The wheels take the rest.
        const double crab = wrapPi(course(s.airVelocity) - heading);
        if (height < 1.6 * std::max(0.7, s.velocity.z)) d.slip = clamp(crab - clamp(crab, -kCrab, kCrab), -0.2, 0.2);
        if (s.onWheels) {
            if (t.touched == 0) t.touched = at.x;
            say(text("touchdown, %.0f ft/min", feet(std::max(0.0, s.velocity.z)) * 60));
            next(Stage::rollingOut);
        } else if (before < -0.35 * t.runway.length() || t.stageTime > 25) {
            return goAround(s, t, "floating too far", ap, dt);
        }
        return d;
    }

    // Bounced, or a gust lifted it: put it down again.
    if (!s.onWheels && height > 0.6 && s.calibrated > 0.75 * model_.approachSpeed) {
        t.sink = 2;
        climb_ = 0;
        next(Stage::flaring);
    }

    // Rolling out.
    phase_ = text("rolling out, %.0f kt", knots(norm(s.velocity)));
    altitude_ = s.position.alt;
    Demand d;
    d.gearDown = true;
    d.airspeed = 0;
    d.throttle = 0;
    d.rolling = true;
    d.brakes = !t.touchAndGo;
    d.flaps = t.touchAndGo ? model_.takeOffFlaps : model_.landingFlaps;
    if (s.onWheels) {
        d.pedals = pedalsAlong(s, t.runway, at);
        d.aside = intoWind(s);
    }
    // Let the nose down. A tail comes down by itself as the speed goes, and the stick holds it there.
    if (s.tailWheel ? s.calibrated > 0.6 * model_.approachSpeed : t.stageTime < 4 && s.calibrated > 0.55 * model_.approachSpeed) {
        d.pitchRate = s.tailWheel ? clamp(0.8 * (0.06 + 0.5 * clamp(0.9 - s.calibrated / model_.approachSpeed, 0, 0.3) - s.pitch), -0.1, 0.1) : -0.07;
    } else {
        d.hands = Controls{};
        if (s.tailWheel && !t.touchAndGo) d.hands->elevator = kStickBack;
    }
    if (t.touchAndGo) {
        if (t.stageTime < 3) return d;
        const double left = t.runway.length() - at.x;
        if (left > 0.8 * model_.takeOffRun) {
            Departure up;
            up.runway = t.runway;
            up.altitude = t.runway.end.alt + 450;
            up.from = at.x;
            up.stage = Departure::Stage::rolling;
            say("and up again");
            become(std::move(up));
            return d;
        }
        say("too little runway left, staying down");
        t.touchAndGo = false;
    }
    const double slowing = -dot(s.acceleration, towardsCourse(heading));
    const double braking = !s.tailWheel ? kBraking : s.pitch > 0.12 ? 0.6 * kBraking : 0; // or it stands on its nose
    // Wheels that go sideways hold less, and may tip it over.
    const double skid = std::max(std::abs(off - wrapPi(s.heading - heading)) / (6 * kDeg), std::abs(s.roll) / (5 * kDeg));
    const double firmly = clamp(1.5 - 1.5 * skid, norm(s.velocity) < 20 ? 0.5 : 0, 1);
    if (t.stageTime > 1.5 && (firmly > 0.9 || slowing > braking)) t.brakes = clamp(t.brakes + 0.25 * (braking - slowing) * dt, 0, s.tailWheel ? 0.35 : 1);
    d.wheelBrakes = t.brakes * firmly;
    if (norm(s.velocity) < 0.7) {
        say(text("stopped on runway %s, %.0f m after touching down", t.runway.label().c_str(), at.x - t.touched));
        Departure stand;
        stand.runway = t.runway;
        become(std::move(stand));
    }
    return d;
}

} // namespace flight
