// The work on and around the deck of a carrier: to a catapult, off it, back into the wires, and out of their way. All of it is flown and
// steered relative to the ship, which moves, and whose landing deck points to the left of where it goes.
#include "pilot_tools.h"

#include <algorithm>
#include <utility>

namespace flight {

namespace {

constexpr double kMarshal = 6500;     // m behind the ship, where the approach begins
constexpr double kPattern = 365;      // m above the deck, until the glide path comes down to it
constexpr double kLineUp = 2.6;       // s a turn towards the middle takes
constexpr double kUnfold = 9.5, kCheck = 5, kRunUp = 3, kBurner = 3.5; // s
constexpr double kTaxi = 5;           // m/s over the deck
constexpr double kWheelbase = 5.4;    // m
constexpr double kWide = 12;          // m to the side of the middle where nobody lands

// From where a landing ends to behind the first catapult, and from a place beside the island to the second. Right of the middle and ahead, m.
std::vector<ShipPoint> wayTo(const Carrier& ship, int catapult, const ShipPoint& from)
{
    const Carrier::Catapult& c = ship.catapult(catapult);
    std::vector<ShipPoint> way;
    // Across the deck first, then in a turn onto the line behind the catapult.
    const ShipPoint behind = c.at(-24);
    if (const double across = behind.right - from.right; std::abs(across) > 12) {
        way.push_back({from.right + 0.2 * across, from.ahead + 9, 0});
        way.push_back({behind.right - std::copysign(9.0, across), behind.ahead - 7, 0});
    } else {
        way.push_back(c.at(-34));
    }
    way.push_back(c.at(-18));
    way.push_back(c.at(-10));
    way.push_back(c.at(0));
    return way;
}

} // namespace

// ---------------------------------------------------------------------------------------------------- commands

void Pilot::standOn(const State& s, std::shared_ptr<Carrier> ship, int catapult)
{
    last_ = s;
    altitude_ = s.position.alt;
    speed_ = model_.cruiseSpeed;
    DeckWork w;
    w.ship = std::move(ship);
    w.catapult = catapult;
    w.there = catapult > 0;
    become(std::move(w));
}

Reply Pilot::landOn(std::shared_ptr<Carrier> ship)
{
    if (onGround()) return {false, "it is on the ground already"};
    if (!model_.usesCarriers()) return {false, "this aircraft has no hook: it cannot land on a ship"};
    if (powerless_) return {false, "not without an engine"};
    if (distance(last_.position, ship->position()) > 500000) return {false, "the ship is too far away"};
    DeckWork w;
    w.stage = DeckWork::Stage::joining;
    w.ship = std::move(ship);
    const std::string name = w.ship->name();
    become(std::move(w));
    return {true, "landing on " + name};
}

const Carrier* Pilot::ship() const
{
    const auto* w = std::get_if<DeckWork>(&task_);
    return w ? w->ship.get() : nullptr;
}

std::optional<DeckTask> Pilot::deckTask() const
{
    using Stage = DeckWork::Stage;
    const auto* w = std::get_if<DeckWork>(&task_);
    if (!w) return {};
    DeckTask t;
    t.ship = w->ship.get();
    const bool on = w->stage >= Stage::spreading && w->stage <= Stage::stroke;
    t.catapult = (w->stage <= Stage::stroke && w->there) || on ? w->catapult : 0;
    t.attached = w->stage >= Stage::checking && w->stage <= Stage::stroke;
    t.shield = w->stage >= Stage::checking && w->stage <= Stage::stroke;
    t.fire = w->stage == Stage::stroke;
    t.hook = w->stage == Stage::final || w->stage == Stage::stopping;
    return t;
}

void Pilot::launched()
{
    if (auto* w = std::get_if<DeckWork>(&task_)) w->off = true;
}

void Pilot::caught(int wire)
{
    if (auto* w = std::get_if<DeckWork>(&task_)) w->wire = wire;
    say(text("caught wire %d", wire));
}

// ---------------------------------------------------------------------------------------------------- flying

// Rolls over the deck along a line of places, at a walk.
Demand Pilot::taxi(const State& s, DeckWork& w, double dt)
{
    const Carrier& ship = *w.ship;
    const ShipPoint bar = ship.local(moved(s.position, s.forward * model_.launchBar));
    const Vec3 moving = s.velocity - ship.velocity();
    const double v = dot(moving, flat(s.forward)), nose = wrapPi(s.heading - ship.heading());
    while (w.next + 1 < w.way.size()) {
        const ShipPoint& to = w.way[w.next];
        if (std::hypot(to.right - bar.right, to.ahead - bar.ahead) > 5) break;
        ++w.next;
    }
    const ShipPoint& to = w.way[w.next];
    const bool last = w.next + 1 == w.way.size();
    double left = std::hypot(to.right - bar.right, to.ahead - bar.ahead), wanted = 0;
    if (w.next > 0) {
        // Onto the line between the last two places, and along it.
        const ShipPoint& from = w.way[w.next - 1];
        const double way = std::atan2(to.right - from.right, to.ahead - from.ahead);
        const double aside = (bar.right - from.right) * std::cos(way) - (bar.ahead - from.ahead) * std::sin(way);
        if (last) left = (to.ahead - bar.ahead) * std::cos(way) + (to.right - bar.right) * std::sin(way);
        wanted = way - std::atan2(aside, 5);
    } else {
        wanted = std::atan2(to.right - bar.right, to.ahead - bar.ahead);
    }
    Demand d;
    d.hands = Controls{};
    d.gearDown = true;
    d.rolling = true;
    d.airspeed = 0;
    d.steering = clamp(1.3 * wrapPi(wanted - nose), -65 * kDeg, 65 * kDeg);
    const double turn = std::abs(*d.steering) / (40 * kDeg);
    const double speed = last ? clamp(0.5 * left, 0, 2) : kTaxi * clamp(1.2 - turn, 0.35, 1);
    w.lever = clamp(w.lever + 0.05 * clamp(speed - v, -1, 1) * dt, 0, 0.25);
    d.throttle = v > speed + 0.5 ? 0 : w.lever + clamp(0.06 * (speed - v), 0, 0.15);
    d.wheelBrakes = clamp(0.25 * (v - speed - 0.3), 0, 0.6);
    if (last && left < 0.25) w.arrived = true;
    if (w.arrived) d.wheelBrakes = 1, d.throttle = 0;
    return d;
}

Demand Pilot::workOnDeck(const State& s, DeckWork& w, const std::vector<Traffic>& traffic, const std::string& ownId, const Autopilot& ap, double dt)
{
    using Stage = DeckWork::Stage;
    Carrier& ship = *w.ship;
    const Vec3 moving = s.velocity - ship.velocity();
    const auto next = [&](Stage stage) { w.stage = stage, w.stageTime = 0; };
    w.stageTime += dt;

    Demand d;
    d.hands = Controls{};
    d.gearDown = true;
    d.rolling = true;
    d.airspeed = 0;
    d.throttle = 0;
    d.wheelBrakes = 1;

    switch (w.stage) {
    case Stage::standing:
        phase_ = "ready";
        d.wingsFolded = d.canopyOpen = true;
        return d;

    case Stage::taxiing: {
        phase_ = text("taxiing to catapult %d", w.catapult);
        // Wait until somebody else is off it.
        if (const std::string& other = ship.catapult(w.catapult).user; !other.empty() && other != ownId) {
            phase_ = "waiting for " + other;
            d.wingsFolded = true;
            return d;
        }
        if (w.stageTime < 7) { // the canopy shuts first
            d.wingsFolded = true;
            return d;
        }
        if (w.way.empty()) w.way = wayTo(ship, w.catapult, ship.local(moved(s.position, s.forward * model_.launchBar))), w.next = 0;
        d = taxi(s, w, dt);
        d.wingsFolded = true;
        if (w.arrived && norm(flat(moving)) < 0.05) w.there = true, next(Stage::spreading);
        return d;
    }

    case Stage::spreading:
        phase_ = text("on catapult %d, spreading the wings", w.catapult);
        d.launchBar = w.stageTime > 3;
        d.flaps = w.stageTime > 6 ? model_.takeOffFlaps : 0;
        if (w.stageTime > kUnfold) next(Stage::checking);
        return d;

    case Stage::checking: {
        phase_ = "checking the controls";
        d.launchBar = true;
        d.flaps = model_.takeOffFlaps;
        d.throttle = 0.15;
        // The stick and the pedals once all the way around.
        const double t = w.stageTime / kCheck, turn = 2 * kPi * t;
        if (t < 1) d.hands = Controls{std::sin(turn), -std::sin(2 * turn), t < 0.5 ? std::sin(2 * turn) : -std::sin(2 * turn)};
        if (w.stageTime > kCheck + 1) {
            say(text("ready on catapult %d", w.catapult));
            next(Stage::tension);
        }
        return d;
    }

    case Stage::tension:
        phase_ = "full power";
        d.launchBar = true;
        d.flaps = model_.takeOffFlaps;
        d.throttle = w.stageTime < kRunUp ? model_.dryThrottle : 1;
        d.wheelBrakes = 0;
        if (powerless_) {
            next(Stage::standing);
            return d;
        }
        if (w.stageTime > kRunUp + kBurner) next(Stage::stroke);
        return d;

    case Stage::stroke:
        phase_ = text("catapult, %.0f kt", knots(s.calibrated));
        d.launchBar = true;
        d.flaps = model_.takeOffFlaps;
        d.throttle = 1;
        d.wheelBrakes = 0;
        if (w.off) {
            say(text("airborne, %.0f kt", knots(s.calibrated)));
            climb_ = speedChange_ = 0;
            next(Stage::away);
        }
        return d;

    case Stage::away: {
        phase_ = "climbing away";
        const double height = s.position.alt - ship.steadyHeight();
        if (w.stageTime > 3.5 && height > 160 && s.calibrated > 1.08 * model_.minSpeed) {
            const auto then = std::move(w.then);
            const double altitude = w.altitude, heading = ship.heading();
            speed_ = model_.cruiseSpeed;
            become(Cruise{heading, Side::shortest});
            altitude_ = altitude;
            if (then)
                if (const Reply reply = then(*this); !reply.accepted) say("not possible: " + reply.message);
            return cruise(s, ap, {0, 0}, dt);
        }
        if (w.stageTime < 3.5) {
            d.hands.reset();
            d.rolling = s.onWheels;
            d.lift = Vec3{0, 0, -kGravity};
            d.maxRollRate = 0.5;
            d.pitchRate = clamp(1.6 * (1.15 * model_.takeOffPitch - s.pitch), -0.12, 0.2);
            d.wheelBrakes = 0;
            d.throttle = 1;
            d.flaps = model_.takeOffFlaps;
            d.gearDown = w.stageTime < 1.5 || height < 2;
            return d;
        }
        d = onSpeed(s, ap, tasFor(s, 1.3 * model_.minSpeed), 0.05, 0.3, {towards(s, ship.heading(), course(s.velocity), Side::shortest, 0.35)}, dt);
        d.throttle = 1;
        d.flaps = model_.takeOffFlaps;
        d.gearDown = false;
        return d;
    }
    default: break;
    }

    // Coming back. All of it relative to the landing deck: along it from the ramp, to its right, above it where it lies without waves.
    const double way = ship.landingHeading();
    const ShipPoint p = Carrier::landing(ship.local(s.position));
    const Vec3 along = towardsCourse(way), aside = rightOf(along);
    const double closing = dot(moving, along), drift = dot(moving, aside);
    altitude_ = s.position.alt;

    if (w.stage == Stage::joining) {
        speed_ = model_.cruiseSpeed;
        const double off = wrapPi(course(moving) - way);
        const bool lined = p.ahead < -2500 && std::abs(p.right) < 0.25 * -p.ahead && std::abs(off) < 0.7 && s.position.alt - ship.steadyHeight() < -p.ahead * std::tan(Carrier::kGlide) + 120;
        if (lined) {
            say("on final for " + ship.name());
            next(Stage::final);
        } else {
            // First to a place far behind the ship and a little to the side that it comes from, then around towards the deck.
            const double side = p.right >= 0 ? 1 : -1, radius = turnRadius(tasFor(s, 1.35 * model_.approachSpeed), 0.45);
            const ShipPoint to = Carrier::fromLanding(-kMarshal, side * (std::abs(off) > 1.2 ? 2 * radius : 0));
            const Vec3 there = offsetNed(s.position, ship.place(to));
            const double away = norm(flat(there));
            if (away < 1.3 * radius) w.around = true;
            if (away > 4 * radius) w.around = false;
            if (away < 15000) speed_ = 1.35 * model_.approachSpeed;
            altitude_ = away < 20000 ? ship.steadyHeight() + kPattern : std::max(s.position.alt, ship.steadyHeight() + kPattern);
            phase_ = text("%.0f km from the approach", away / 1000);
            return cruise(s, ap, towards(s, w.around ? way : course(there), course(s.velocity), w.around ? (side > 0 ? Side::left : Side::right) : Side::shortest, 0.45), dt);
        }
    }

    if (w.stage == Stage::final) {
        const Vec3 tip = s.forward * -model_.hookBehind + s.down * model_.hookBelow;
        const double before = Carrier::kTouch - Carrier::landing(ship.local(moved(s.position, tip))).ahead; // m that the hook has to go
        const double height = s.position.alt - tip.z - ship.steadyHeight(), glide = before * std::tan(Carrier::kGlide);
        phase_ = text("final, %.1f km to go, %.0f ft above the deck", std::max(0.0, before) / 1000, feet(height));
        if (s.onWheels) {
            say(text("on the deck, %.0f ft/min", feet(std::max(0.0, moving.z)) * 60));
            next(Stage::stopping);
        } else {
            const auto up = [&](const std::string& why) {
                say("waved off: " + why);
                DeckWork again;
                again.ship = w.ship;
                again.stage = Stage::away;
                again.altitude = ship.steadyHeight() + kPattern;
                if (w.attempts < 3) again.then = [back = w.ship, n = w.attempts + 1](Pilot& pilot) {
                    const Reply reply = pilot.landOn(back);
                    if (auto* work = std::get_if<DeckWork>(&pilot.task_)) work->attempts = n;
                    return reply;
                };
                become(std::move(again));
                Demand u = onSpeed(s, ap, tasFor(s, 1.25 * model_.minSpeed), 0.05, 0.3, {0, 0.2}, dt);
                u.throttle = 1;
                u.gearDown = true;
                u.flaps = model_.takeOffFlaps;
                return u;
            };
            if (before < 260 && before > 140) {
                if (std::abs(p.right) > 6 || std::abs(height - glide) > 5 || std::abs(drift) > 4) return up("not lined up");
                for (const Traffic& t : traffic) {
                    const ShipPoint o = ship.local(t.position);
                    if (t.id == ownId || o.above > 20 || o.above < -5 || !Carrier::onDeck(o.right, o.ahead)) continue;
                    const ShipPoint there = Carrier::landing(o);
                    if (std::abs(there.right) < kWide && there.ahead > 0) return up(t.id + " is on the landing deck");
                }
            }
            if (before < -140) return up("no wire");
            // Slow enough that it hangs in the air at the right angle: then the hook is as low as it has to be.
            const bool near = glide < kPattern + 60;
            if (near && std::abs(s.roll) < 0.1) w.trim = clamp(w.trim + 0.6 * (s.alpha - model_.approachAlpha) * dt * 20, -6, 8);
            const double approach = near ? model_.approachSpeed + w.trim : 1.35 * model_.approachSpeed;
            const double steady = closing * std::tan(Carrier::kGlide);
            const double wanted = std::min(glide, kPattern);
            const double sink = clamp((glide < kPattern ? steady : 0) + (before < 1200 ? 0.45 : 0.2) * (height - wanted), -4, 2 * steady);
            const double quick = before < 1500 ? 1 / kLineUp : 0.16;
            const Sideways line{clamp(-quick * quick * p.right - 2 * quick * drift, -2.5, 2.5), 0.35};
            d = descend(s, ap, sink, tasFor(s, approach), line, before < 1200 ? 2.0 : 0.9, dt);
            d.hook = near;
            d.gearDown = near;
            d.flaps = near ? 1 : 0.5;
            return d;
        }
    }

    if (w.stage == Stage::stopping) {
        d.hook = true;
        d.flaps = model_.landingFlaps;
        d.wheelBrakes = 0;
        d.steering = clamp(-1.2 * wrapPi(s.heading - way) - 0.01 * p.right, -0.1, 0.1);
        // Full power until the wire holds: it may miss all of them.
        d.throttle = w.wire ? (w.stageTime > 1.5 ? 0 : model_.dryThrottle) : 1;
        d.afterburner = false;
        phase_ = w.wire ? text("caught wire %d, %.0f kt", w.wire, knots(norm(moving))) : "on the deck";
        if (!w.wire && p.ahead > 165) {
            say("bolter: no wire");
            DeckWork again;
            again.ship = w.ship;
            again.stage = Stage::away;
            again.altitude = ship.steadyHeight() + kPattern;
            again.then = [back = w.ship](Pilot& pilot) { return pilot.landOn(back); };
            become(std::move(again));
            climb_ = speedChange_ = 0;
            return d;
        }
        if (w.wire && norm(moving) < 0.4) {
            d.wheelBrakes = 1;
            if (w.stageTime > 4) {
                say(text("stopped, %.0f m after the ramp", p.ahead));
                next(Stage::clearing);
            }
        }
        return d;
    }

    if (w.stage == Stage::clearing) {
        // Out of the way of the next one: flaps in, wings up, and on to the first catapult.
        phase_ = "leaving the landing deck";
        d.wingsFolded = w.stageTime > 4;
        if (w.stageTime < 5) return d;
        if (w.way.empty()) w.catapult = 1, w.way = wayTo(ship, 1, ship.local(moved(s.position, s.forward * model_.launchBar))), w.next = 0;
        d = taxi(s, w, dt);
        d.wingsFolded = true;
        if (w.arrived && norm(flat(moving)) < 0.05) {
            say("on catapult 1, ready");
            standOn(s, w.ship, 1);
        }
        return d;
    }
    return d;
}

} // namespace flight
