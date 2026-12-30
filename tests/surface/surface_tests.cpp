// Moves ships and ground vehicles without sen and checks that they behave like ships and ground vehicles.
//
//   surface_tests             runs everything
//   surface_tests <case>...   runs these cases, such as "turn"; -v also prints what was measured
#include "surface/traffic.h"
#include "surface/vehicle.h"

#include <chrono>
#include <cstdio>
#include <cstring>
#include <functional>
#include <sstream>

using namespace surface;
using namespace flight;

namespace {

bool verbose = false;
std::vector<std::string> failures;

void check(bool ok, const std::string& what)
{
    if (!ok && failures.size() < 20) failures.push_back(what);
}

void measure(const std::string& what, double value, double least, double most)
{
    std::ostringstream line;
    line << what << " is " << value << ", allowed " << least << " to " << most;
    const bool ok = value >= least && value <= most;
    if (verbose) std::printf("    %s %s\n", ok ? " " : "!", line.str().c_str());
    check(ok, line.str());
}

const std::vector<Model>& models()
{
    static const std::vector<Model> list = loadModels(MODEL_FOLDER);
    return list;
}

const Model& model(const std::string& id)
{
    for (const Model& m : models())
        if (m.id == id) return m;
    throw std::runtime_error("no model " + id);
}

const GeoPoint kSea {36.8, -7.5, 0}; // the Gulf of Cadiz
const GeoPoint kLand {37.3, -6.5, 50};

double pace(const Unit& u) { return std::hypot(u.motion().velocity.x, u.motion().velocity.y); }
double knots(const Unit& u) { return pace(u) / kKnot; }
double kmh(const Unit& u) { return pace(u) * 3.6; }
double degrees(double radians) { return radians / kDeg; }

// A piece of the world with some units in it. The ground is a function of metres north and east.
struct World {
    Ground ground;
    Coast coast;
    Sea sea;
    std::vector<Other> others;
    std::vector<std::unique_ptr<Unit>> units;
    std::function<double(double, double)> height; // without one nobody knows the ground
    std::function<Soil(double, double)> soil;
    GeoPoint origin = kLand;
    std::size_t questions = 0;
    double time = 0;

    Vessel& ship(const std::string& id, const std::string& name, const Vec3& at = {}, double heading = 0, double speed = 0)
    {
        origin = kSea;
        auto v = std::make_unique<Vessel>(name, model(id), moved(kSea, at), heading * kDeg, 7);
        if (speed > 0) v->startAt(speed * kKnot), v->steer(heading * kDeg, speed * kKnot);
        Vessel& r = *v;
        units.push_back(std::move(v));
        return r;
    }
    Vehicle& car(const std::string& id, const std::string& name, const Vec3& at = {}, double heading = 0)
    {
        if (!height) height = [](double, double) { return 50; };
        if (!soil) soil = [](double, double) { return Soil::paved; };
        auto v = std::make_unique<Vehicle>(name, model(id), moved(kLand, at), heading * kDeg, 7);
        Vehicle& r = *v;
        units.push_back(std::move(v));
        return r;
    }
    void run(double seconds, const std::function<void()>& look = {})
    {
        constexpr double dt = 0.05;
        for (double t = 0; t < seconds; t += dt) {
            others.clear();
            for (const auto& u : units) others.push_back({u->name(), u->motion().position, u->motion().velocity, u->motion().heading, u->model().vessel, !u->model().vessel});
            Surroundings around {ground, coast, sea, others};
            for (const auto& u : units) {
                const Motion before = u->motion();
                u->step(dt, around);
                // Nothing jumps, and the velocity is the one that it really moves with.
                const Vec3 moved = offsetNed(before.position, u->motion().position) * (1 / dt);
                const double off = std::hypot(moved.x - u->motion().velocity.x, moved.y - u->motion().velocity.y);
                if (!u->lost() && off > 0.5 + 0.05 * pace(*u)) check(false, u->name() + " jumps: " + std::to_string(off) + " m/s off");
                if (!std::isfinite(u->motion().position.lat + u->motion().position.alt + u->motion().roll + u->motion().pitch)) return check(false, u->name() + " has lost itself after " + std::to_string(time) + " s: roll " + std::to_string(u->motion().roll) + ", pitch " + std::to_string(u->motion().pitch) + ", height " + std::to_string(u->motion().position.alt));
            }
            for (const GroundQuestion& q : ground.ask(10)) {
                ++questions;
                if (!height) continue;
                const Vec3 at = offsetNed(origin, q.at);
                ground.learn(q.id, height(at.x, at.y), soil(at.x, at.y));
            }
            ground.advance(dt);
            sea.advance(dt);
            time += dt;
            if (look) look();
        }
    }
    // Seconds until it is so, or `most`.
    double until(double most, const std::function<bool()>& so)
    {
        double t = 0;
        for (; t < most && !so(); t += 0.5) run(0.5);
        return t;
    }
};

bool heard(Unit& u, const std::string& text)
{
    for (const std::string& n : u.takeNews())
        if (n.find(text) != std::string::npos) return true;
    return false;
}

const std::vector<std::pair<std::string, std::function<void()>>> kCases = {
    {"speed", [] {
        for (const Model& m : models()) {
            if (!m.vessel) continue;
            World w;
            Vessel& s = w.ship(m.id, m.id);
            check(s.steer(90 * kDeg, 99).accepted, m.id + " takes a course");
            const double half = w.until(3000, [&] { return pace(s) > 0.5 * m.ship.maxSpeed; });
            w.run(m.length > 200 ? 2400 : 900);
            measure(m.id + ": knots at most", knots(s), 0.94 * m.ship.maxSpeed / kKnot, 1.06 * m.ship.maxSpeed / kKnot);
            measure(m.id + ": s to half of it", half, 2, m.ship.displacement > 5e7 ? 900 : 200);
            measure(m.id + ": heading", degrees(s.motion().heading), 88.5, 91.5);
            s.setSpeed(0.6 * m.ship.maxSpeed);
            w.run(m.length > 200 ? 2400 : 900);
            measure(m.id + ": knots at 60 %", knots(s), 0.56 * m.ship.maxSpeed / kKnot, 0.64 * m.ship.maxSpeed / kKnot);
        }
    }},
    {"turn", [] {
        for (const Model& m : models()) {
            if (!m.vessel) continue;
            World w;
            const double cruise = m.ship.cruiseSpeed / kKnot;
            Vessel& s = w.ship(m.id, m.id, {}, 0, cruise);
            w.run(120);
            const GeoPoint from = s.motion().position;
            double most = 0, side = 0, slowest = 99, outward = 0;
            s.steer(179 * kDeg, 0);
            const double time = w.until(1500, [&] {
                const Vec3 at = offsetNed(from, s.motion().position);
                most = std::max(most, at.x), side = std::max(side, at.y), slowest = std::min(slowest, knots(s)), outward = std::min(outward, degrees(s.motion().roll));
                return s.motion().heading > 178 * kDeg && s.motion().heading < 185 * kDeg && std::abs(s.motion().rates.z) < 0.1 * kDeg;
            });
            measure(m.id + ": s for half a turn", time, 10, 700);
            measure(m.id + ": lengths ahead in the turn", most / m.length, 1, 6.5);
            measure(m.id + ": lengths aside in the turn", side / m.length, 0.8 * m.ship.tacticalDiameter, 3 * m.ship.tacticalDiameter);
            measure(m.id + ": knots lost in the turn", cruise - slowest, 0.1, 0.5 * cruise);
            measure(m.id + ": degrees of list outward", outward, -14, -0.02);
        }
    }},
    {"stop", [] {
        for (const char* id : {"frigate", "tanker", "tug"}) {
            World w;
            const Model& m = model(id);
            Vessel& s = w.ship(id, id, {}, 0, m.ship.cruiseSpeed / kKnot);
            w.run(60);
            const GeoPoint from = s.motion().position;
            s.stop();
            const double time = w.until(3600, [&] { return pace(s) < 0.4; });
            measure(m.id + ": s to stop", time, 15, m.length > 200 ? 1800 : 240);
            measure(m.id + ": lengths to stop", distance(from, s.motion().position) / m.length, 1, m.length > 200 ? 20 : 8);
            w.run(300);
            measure(m.id + ": knots after it", knots(s), 0, 0.8);
        }
    }},
    {"route", [] {
        for (const char* id : {"frigate", "ferry", "fishing"}) {
            World w;
            w.sea.set(-1, Vec3 {0, 8, 0});
            Vessel& s = w.ship(id, id, {}, 0, 5);
            const double leg = 25 * model(id).length;
            const std::vector<Vec3> points {{leg, 0, 0}, {leg, leg, 0}, {0, leg, 0}};
            std::vector<GeoPoint> route;
            for (const Vec3& p : points) route.push_back(moved(kSea, p));
            check(s.followRoute(route, false, w.coast).accepted, "takes the route");
            std::vector<double> nearest(3, 1e9);
            double off = 0;
            w.until(4 * 3600, [&] {
                for (std::size_t i = 0; i < 3; ++i) nearest[i] = std::min(nearest[i], distance(s.motion().position, route[i]));
                const Vec3 at = offsetNed(kSea, s.motion().position);
                if (at.y > 0.5 * leg && at.y < 0.7 * leg && at.x > 0.5 * leg) off = std::max(off, std::abs(at.x - leg));
                return s.task() == Task::hold && pace(s) < 0.5;
            });
            for (std::size_t i = 0; i < 3; ++i) measure(std::string(id) + ": lengths to point " + std::to_string(i + 1), nearest[i] / model(id).length, 0, 3.5);
            measure(std::string(id) + ": lengths off the line", off / model(id).length, 0, 0.6);
            check(s.phase() == "waiting there", std::string(id) + " waits at the end, but is " + s.phase());
        }
    }},
    {"follow", [] {
        World w;
        Vessel& lead = w.ship("frigate", "lead", {}, 0, 14);
        Vessel& second = w.ship("patrol", "second", {-1500, 400, 0}, 0, 10);
        check(!second.follow("second", 0, 500).accepted, "nobody follows themselves");
        check(!second.follow("lead", 0, 10).accepted, "that is too close");
        check(second.follow("lead", 0, 500).accepted, "follows");
        w.run(900);
        const auto off = [&](double right, double behind) {
            const double h = std::atan2(lead.motion().velocity.y, lead.motion().velocity.x);
            const Vec3 d = offsetNed(lead.motion().position, second.motion().position);
            return std::hypot(d.x * std::cos(h) + d.y * std::sin(h) + behind, d.y * std::cos(h) - d.x * std::sin(h) - right);
        };
        measure("m off its place", off(0, 500), 0, 40);
        lead.steer(120 * kDeg, 14 * kKnot);
        double nearest = 1e9;
        w.run(900, [&] { nearest = std::min(nearest, distance(lead.motion().position, second.motion().position)); });
        measure("m off its place after a turn", off(0, 500), 0, 50);
        measure("m between them", nearest, 250, 600);
        w.units.erase(w.units.begin());
        w.run(5);
        check(heard(second, "cannot see lead"), "tells that the leader is gone");
    }},
    {"meet", [] {
        struct Meeting { const char* what; Vec3 at; double heading, speed; };
        for (const Meeting& m : {Meeting {"head on", {9000, 60, 0}, 180, 14}, Meeting {"from starboard", {4000, 4000, 0}, 270, 14}, Meeting {"overtaking", {1500, 30, 0}, 0, 5}, Meeting {"from port", {4000, -4000, 0}, 90, 14}}) {
            for (const char* id : {"frigate", "cargo"}) {
                World w;
                Vessel& us = w.ship(id, "us", {}, 0, 14);
                Vessel& them = w.ship("cargo", "them", m.at, m.heading, m.speed);
                double nearest = 1e9;
                std::string first;
                w.run(1500, [&] {
                    nearest = std::min(nearest, distance(us.motion().position, them.motion().position));
                    if (first.empty()) first = !us.avoiding().empty() ? "us" : !them.avoiding().empty() ? "them" : "";
                });
                const std::string what = std::string(id) + ", " + m.what;
                measure(what + ": m between them", nearest, 350, 3000);
                if (m.what == std::string("from starboard") || m.what == std::string("overtaking")) check(first == "us", what + ": we give way, not " + first);
                if (m.what == std::string("from port")) check(first == "them", what + ": they give way, not " + first);
                measure(what + ": back on course", degrees(std::abs(wrapPi(us.motion().heading))), 0, 3);
            }
        }
    }},
    {"coast", [] {
        // Towards Huelva from the sea.
        World w;
        w.coast.load(std::string(MODEL_FOLDER) + "/coast.txt");
        Vessel& s = w.ship("frigate", "f", {}, 0, 18);
        check(!s.followRoute({GeoPoint {37.6, -6.9, 0}}, false, w.coast).accepted, "no route onto land");
        check(!s.followRoute({GeoPoint {36.7, -3.5, 0}}, false, w.coast).accepted, "no route across land");
        check(s.followRoute({GeoPoint {37.0, -7.2, 0}}, false, w.coast).accepted, "a route at sea");
        s.steer(0, 18 * kKnot);
        double nearest = 1e9;
        w.run(2 * 3600, [&] { nearest = std::min(nearest, w.coast.land(s.motion().position) ? 0 : w.coast.away(s.motion().position)); });
        measure("m to the land", nearest, 500, 20000);
        check(!s.aground(), "does not run aground");
    }},
    {"anchor", [] {
        World w;
        w.sea.set(-1, Vec3 {0, 10, 0});
        Vessel& s = w.ship("cargo", "c", {}, 0, 6);
        check(s.anchor().accepted, "anchors");
        w.run(900);
        check(s.anchored(), "lies at anchor, but is " + s.phase());
        const GeoPoint at = s.motion().position;
        w.run(3600);
        measure("m that it moved in an hour", distance(at, s.motion().position), 0, 450);
        measure("degrees between bow and wind", degrees(std::abs(wrapPi(s.motion().heading - 270 * kDeg))), 0, 25);
        s.steer(0, 8 * kKnot);
        w.run(600);
        check(heard(s, "weighing anchor"), "weighs the anchor");
        measure("knots after it", knots(s), 7, 9);
    }},
    {"engines", [] {
        World w;
        Vessel& s = w.ship("frigate", "f", {}, 0, 28);
        w.run(600);
        const double fuel = s.fuel();
        w.run(600);
        const double fast = 6 * (fuel - s.fuel());
        measure("kg of fuel an hour at full speed", fast, 6000, 14000);
        s.setSpeed(14 * kKnot);
        w.run(900);
        const double before = s.fuel();
        w.run(600);
        measure("kg of fuel an hour at 14 kt", 6 * (before - s.fuel()), 500, 2500);
        s.setSpeed(28 * kKnot);
        s.fail(Failure::engineFailure, 0);
        w.run(900);
        measure("knots with one shaft", knots(s), 15, 25);
        measure("degrees off the course with one shaft", degrees(std::abs(wrapPi(s.motion().heading))), 0, 6);
        s.fail(Failure::engineFailure, 1);
        w.run(1500);
        measure("knots without engines", knots(s), 0, 3);
        check(s.repair().accepted, "can be repaired");
        s.fail(Failure::engineFire, 0);
        check(s.burning(), "burns");
        w.run(400);
        check(!s.burning() && heard(s, "the fire is out"), "the crew puts the fire out");
        s.fail(Failure::powerLoss, -1);
        check(!s.powered() && s.radarTurns() == 0, "no electricity, no radar");
        w.run(100);
        check(s.powered(), "the generators come back");
        s.repair();
        s.steer(0, 15 * kKnot);
        w.run(600);
        s.fail(Failure::steeringStuck, -1);
        const double wheel = s.wheel();
        s.steer(120 * kDeg, 0);
        w.run(60);
        check(s.wheel() == wheel, "the rudder is stuck");
    }},
    {"flooding", [] {
        World w;
        Vessel& s = w.ship("frigate", "f", {}, 0, 12);
        s.fail(Failure::flooding, -1);
        double deepest = 0;
        w.run(4 * 3600, [&] { deepest = std::max(deepest, s.sinkage()); });
        measure("m deeper with one leak", deepest, 0.02, 2.5);
        check(!s.lost() && heard(s, "the leaks are closed"), "one leak can be closed");
        for (int i = 0; i < 14; ++i) s.fail(Failure::flooding, -1);
        const double time = w.until(4 * 3600, [&] { return s.lost(); });
        measure("minutes until she sinks", time / 60, 3, 180);
        check(heard(s, "") , "tells it");
        World v;
        Vessel& boat = v.ship("fishing", "b");
        boat.fail(Failure::flooding, -1);
        v.run(3 * 3600);
        check(!boat.lost(), "a boat closes one leak too");
    }},
    {"waves", [] {
        for (const auto& [id, most] : {std::pair {"container", 12.0}, std::pair {"frigate", 14.0}, std::pair {"fishing", 32.0}}) {
            double calm = 0, rough = 0, heave = 0;
            for (const int state : {1, 6}) {
                World w;
                w.sea.set(state, Vec3 {0, 14, 0});
                Vessel& s = w.ship(id, id, {}, 0, 8);
                w.run(600, [&] {
                    double& worst = state == 1 ? calm : rough;
                    worst = std::max(worst, degrees(std::abs(s.motion().roll)));
                    if (state == 6) heave = std::max(heave, std::abs(s.motion().position.alt));
                });
            }
            measure(std::string(id) + ": degrees of roll in a calm sea", calm, 0, 4);
            measure(std::string(id) + ": degrees of roll in a rough sea", rough, 2, most);
            measure(std::string(id) + ": m up and down in a rough sea", heave, 0.3, 5);
        }
    }},
    {"road", [] {
        for (const Model& m : models()) {
            if (m.vessel) continue;
            World w;
            Vehicle& v = w.car(m.id, m.id);
            v.steer(0, 99);
            const double to50 = w.until(120, [&] { return kmh(v) > 50; });
            w.run(m.id == "hemtt" ? 200 : 90);
            measure(m.id + ": km/h at most", kmh(v), 0.93 * m.car.roadSpeed * 3.6, 1.02 * m.car.roadSpeed * 3.6);
            measure(m.id + ": s to 50 km/h", to50, 3, m.car.mass > 2e4 ? 30 : 16);
            const double speed = pace(v), fuel = v.fuel();
            const GeoPoint from = v.motion().position;
            w.run(60);
            measure(m.id + ": kg of fuel for 100 km", (fuel - v.fuel()) / distance(from, v.motion().position) * 1e5, 3, 700);
            const GeoPoint brake = v.motion().position;
            v.stop();
            w.until(120, [&] { return pace(v) < 0.1; });
            const double way = distance(brake, v.motion().position);
            measure(m.id + ": m to stop", way, speed * speed / 2 / m.car.braking, speed * speed / 2 / 1.0 + 10);
            measure(m.id + ": m above the road", v.motion().position.alt - 50, -0.05, 0.05);
            // A corner on a route.
            const GeoPoint here = v.motion().position;
            v.setSpeed(12);
            check(v.followRoute({moved(here, {200, 0, 0}), moved(here, {200, 200, 0})}, false, w.coast).accepted, "takes a route");
            double off = 0, lean = 0;
            const double time = w.until(200, [&] {
                const Vec3 at = offsetNed(here, v.motion().position);
                off = std::max(off, at.x - 200);
                lean = std::max(lean, std::abs(degrees(v.motion().roll)));
                return v.task() == Task::stopped && pace(v) < 0.1;
            });
            measure(m.id + ": s for the route", time, 34, 120);
            measure(m.id + ": m past the corner", off, -8, 6);
            measure(m.id + ": degrees of lean", lean, 0.05, 6);
            measure(m.id + ": m to the end", distance(v.motion().position, moved(here, {200, 200, 0})), 0, 5);
        }
    }},
    {"field", [] {
        // Hills of 12 m, 300 m from top to top: up to 14 degrees.
        const auto hills = [](double x, double y) { return 50 + 6 * std::sin(x / 48) + 3 * std::cos(y / 40); };
        for (const char* id : {"m1a2", "hmmwv", "hemtt"}) {
            World w;
            w.height = hills;
            w.soil = [](double, double) { return Soil::firm; };
            Vehicle& v = w.car(id, id);
            w.run(2);
            v.steer(0, 99);
            double off = 0, pitch = 0, bump = 0, fastest = 0;
            w.run(10);
            w.run(100, [&] {
                const Vec3 at = offsetNed(kLand, v.motion().position);
                off = std::max(off, std::abs(v.motion().position.alt - hills(at.x, at.y)));
                pitch = std::max(pitch, std::abs(degrees(v.motion().pitch)));
                bump = std::max(bump, std::abs(v.motion().acceleration.z));
                fastest = std::max(fastest, kmh(v));
            });
            measure(std::string(id) + ": m off the ground", off, 0, 0.5);
            measure(std::string(id) + ": degrees of slope", pitch, 5, 12);
            measure(std::string(id) + ": m/s^2 up and down", bump, 0.3, 9);
            measure(std::string(id) + ": km/h", fastest, 15, 1.02 * model(id).car.fieldSpeed * 3.6);
            measure(std::string(id) + ": questions about the ground each second", static_cast<double>(w.questions) / w.time, 1, 60);
        }
        // A cliff.
        World w;
        w.height = [](double x, double) { return x > 150 ? 90.0 : 50.0; };
        Vehicle& v = w.car("m1a2", "v");
        v.steer(0, 10);
        w.run(90);
        measure("m to the cliff", 150 - offsetNed(kLand, v.motion().position).x, 2, 25);
        check(heard(v, "too steep"), "tells that it is too steep");
    }},
    {"water", [] {
        const auto lake = [](double x, double) { return x > 200 && x < 400 ? Soil::water : Soil::firm; };
        const auto bed = [](double x, double) { return x > 200 && x < 400 ? 49.0 : 50.0; };
        World w;
        w.soil = lake, w.height = bed;
        Vehicle& v = w.car("hmmwv", "v");
        v.steer(0, 10);
        w.run(90);
        measure("m to the water", 200 - offsetNed(kLand, v.motion().position).x, 1, 25);
        check(heard(v, "water ahead"), "tells that there is water");
        World s;
        s.soil = lake, s.height = bed;
        Vehicle& b = s.car("btr80", "b");
        b.steer(0, 10);
        double slowest = 99;
        s.run(200, [&] { const double x = offsetNed(kLand, b.motion().position).x; if (x > 280 && x < 380) slowest = std::min(slowest, kmh(b)); });
        measure("km/h swimming", slowest, 5, 10);
        measure("m that the carrier went", offsetNed(kLand, b.motion().position).x, 420, 3000);
    }},
    {"column", [] {
        World w;
        Vehicle& lead = w.car("m1a2", "a");
        std::vector<Vehicle*> rest;
        for (int i = 1; i < 5; ++i) rest.push_back(&w.car(i % 2 ? "hemtt" : "hmmwv", "v" + std::to_string(i), {-25.0 * i, 0, 0}));
        for (std::size_t i = 0; i < rest.size(); ++i) check(rest[i]->follow(i == 0 ? "a" : rest[i - 1]->name(), 0, 30).accepted, "follows");
        lead.followRoute({moved(kLand, {600, 0, 0}), moved(kLand, {600, 600, 0}), moved(kLand, {0, 600, 0})}, false, w.coast);
        lead.setSpeed(12);
        double nearest = 1e9, farthest = 0;
        w.run(130, [&] {
            const Unit* before = &lead;
            for (const Vehicle* v : rest) {
                const double gap = distance(before->motion().position, v->motion().position);
                nearest = std::min(nearest, gap), farthest = std::max(farthest, gap);
                before = v;
            }
        });
        if (verbose) for (const auto& u : w.units) { const Vec3 at = offsetNed(kLand, u->motion().position); std::printf("      %s at %.0f %.0f, %.0f km/h, %s\n", u->name().c_str(), at.x, at.y, kmh(*u), u->phase().c_str()); }
        measure("m between two in the column at least", nearest, 11, 40);
        measure("m between two in the column at most", farthest, 25, 100);
        w.until(200, [&] { return pace(lead) < 0.1; });
        w.run(20);
        for (const Vehicle* v : rest) measure(v->name() + " stands: km/h", kmh(*v), 0, 0.5);
        // Somebody stands in the way.
        World b;
        Vehicle& v = b.car("hmmwv", "v");
        b.car("hemtt", "wall", {150, 0, 0}, 90);
        v.followRoute({moved(kLand, {400, 0, 0})}, false, b.coast);
        double gap = 1e9;
        const double time = b.until(180, [&] { gap = std::min(gap, distance(v.motion().position, b.units[1]->motion().position)); return v.task() == Task::stopped; });
        measure("m past the one who stands there", gap, 5.5, 30);
        measure("s to get past", time, 20, 120);
    }},
    {"vehicle-failures", [] {
        World w;
        Vehicle& v = w.car("m1a2", "v");
        v.steer(0, 15);
        w.run(40);
        v.fail(Failure::trackLost, -1);
        w.run(30);
        measure("km/h without a track", kmh(v), 0, 0.5);
        v.repair();
        v.steer(0, 15);
        w.run(40);
        v.fail(Failure::coolantLeak, -1);
        w.run(300);
        check(v.has(Failure::engineFailure) && heard(v, "overheated"), "the engine overheats without coolant");
        measure("km/h without an engine", kmh(v), 0, 0.5);
        v.repair();
        v.fail(Failure::engineFire, -1);
        check(v.burning(), "burns");
        w.run(100);
        check(!v.burning(), "the fire goes out");
        v.repair();
        v.fail(Failure::fuelLeak, -1);
        v.steer(0, 15);
        w.run(700);
        check(v.fuel() == 0 && heard(v, "out of fuel"), "runs out of fuel");
        World b;
        Vehicle& t = b.car("hmmwv", "t");
        t.steer(0, 25);
        b.run(60);
        const GeoPoint from = t.motion().position;
        t.fail(Failure::brakeFailure, -1);
        t.stop();
        b.until(300, [&] { return pace(t) < 0.1; });
        measure("m to stop without brakes", distance(from, t.motion().position), 250, 3000);
        check(!t.fail(Failure::flooding, -1).accepted, "a vehicle is not flooded");
        for (const Model& m : models()) check(m.failures().size() > 5, m.id + " has failures");
    }},
    {"turret", [] {
        World w;
        Vehicle& v = w.car("m1a2", "v");
        v.steer(0, 8);
        w.run(20);
        check(v.aim(90 * kDeg, 5 * kDeg).accepted, "aims");
        w.run(1);
        measure("degrees after a second", degrees(v.turret()), 35, 45);
        w.run(5);
        v.steer(60 * kDeg, 8);
        w.run(30);
        measure("the turret stays on its bearing", degrees(wrapPi(v.motion().heading + v.turret())), 88, 92);
        v.stow();
        w.run(10);
        measure("degrees when stowed", degrees(v.turret()), -0.5, 0.5);
        check(!w.car("car", "c", {50, 50, 0}).aim(0, 0).accepted, "a car has no turret");
        check(v.openHatch(true).accepted && v.hatchOpen(), "opens the hatch");
        for (const Gauge& g : v.gauges()) check(!g.system.empty() && !g.name.empty() && std::isfinite(g.value), "a gauge without a name");
    }},
    {"coasts", [] {
        Coast c;
        c.load(std::string(MODEL_FOLDER) + "/coast.txt");
        struct Place { const char* name; double lat, lon; bool land; };
        for (const Place& p : {Place {"Madrid", 40.4, -3.7, true}, Place {"Alboran", 36, -3.5, false}, Place {"Atlantic", 45, -30, false}, Place {"Mallorca", 39.6, 3, true}, Place {"Gulf of Cadiz", 36.8, -7.5, false},
                               Place {"Kansas", 38.5, -98, true}, Place {"Pacific", 0, -150, false}, Place {"Fiji line", -20, 179.9, false}, Place {"Siberia", 65, 120, true}, Place {"Australia", -25, 135, true}, Place {"Antarctica", -80, 10, true}})
            check(c.land({p.lat, p.lon, 0}) == p.land, std::string(p.name) + " is wrong");
        double until = 0;
        check(c.blocked({36, -8, 0}, {39.5, 0.5, 0}, &until), "Spain is in the way");
        measure("km to it", until / 1000, 50, 250);
        check(!c.blocked({36, -8, 0}, {36.5, -7.5, 0}), "nothing is in the way");
        const auto begin = std::chrono::steady_clock::now();
        double sum = 0;
        for (int i = 0; i < 20000; ++i) sum += c.away({36 + 0.0001 * i, -7 + 0.0001 * i, 0});
        measure("microseconds to find the coast", std::chrono::duration<double, std::micro>(std::chrono::steady_clock::now() - begin).count() / 20000, 0, 200);
        check(sum > 0, "finds no coast");
    }},
    {"ais", [] {
        AisDecoder d;
        const auto a = d.read("!AIVDM,1,1,,B,177KQJ5000G?tO`K>RA1wUbN0TKH,0*5C\r\n");
        check(a.has_value() && a->mmsi == 477553000 && a->status == 5 && a->position && a->heading && a->course, "reads where a ship is");
        if (a && a->position) measure("latitude", a->position->lat, 47.5828, 47.5829), measure("longitude", a->position->lon, -122.3459, -122.3458), measure("heading", degrees(*a->heading), 180.9, 181.1), measure("course", degrees(*a->course), 50.9, 51.1);
        check(!d.read("\\s:rORBCOMM000,c:1426032000*5E\\!AIVDM,2,1,1,A,55?MbV02;H;s<HtKR20EHE:0@T4@Dn2222222216L961O5Gf0NSQEp6ClRp8,0*1C"), "waits for the second part");
        const auto b = d.read("!AIVDM,2,2,1,A,88888888880,2*25");
        check(b && b->mmsi == 351759000 && b->name == std::string("EVER DIADEM") && b->destination == std::string("NEW YORK") && b->type == 70, "reads who a ship is");
        if (b && b->bow) measure("length", *b->bow + *b->stern, 294, 296), measure("draught", b->draught.value_or(0), 12, 12.3);
        check(d.errors() == 0, "no errors so far");
        check(!d.read("!AIVDM,1,1,,B,177KQJ5000G?tO`K>RA1wUbN0TKH,0*5D") && d.errors() == 1, "a wrong checksum");
        for (const char* bad : {"", "!", "!AIVDM", "!AIVDM*00", "$GPGGA,1*00", "!AIVDM,1,1,,B*0F", "!AIVDM,9,9,,,,0*2C", "hello"}) check(!d.read(bad), std::string("does not take ") + bad);
        // Broken lines of all sorts.
        std::uint32_t seed = 1;
        for (int i = 0; i < 20000; ++i) {
            std::string line = "!AIVDM,1,1,,B,177KQJ5000G?tO`K>RA1wUbN0TKH,0";
            for (int k = 0; k < 4; ++k) seed = seed * 1664525u + 1013904223u, line[1 + (seed >> 8) % (line.size() - 1)] = static_cast<char>(seed >> 24);
            unsigned sum = 0;
            for (std::size_t c = 1; c < line.size(); ++c) sum ^= static_cast<unsigned char>(line[c]);
            char end[8];
            std::snprintf(end, sizeof end, "*%02X", sum);
            d.read(line + end);
        }
        measure("s between reports at anchor", reportEvery(0, false, true, false), 180, 180);
        measure("s between reports at 20 kt", reportEvery(20 * kKnot, false, false, false), 6, 6);
    }},
    {"tracks", [] {
        Track t;
        Sea sea;
        AisReport r;
        r.mmsi = 1, r.position = kSea, r.speed = 10, r.course = 0;
        t.learn(r);
        double jump = 0;
        for (int i = 0; i < 60; ++i) {
            GeoPoint before = t.motion().position;
            for (int k = 0; k < 200; ++k) {
                t.step(0.05, sea, 0);
                if (i + k > 0) jump = std::max(jump, distance(before, t.motion().position) / 0.05);
                before = t.motion().position;
            }
            r.position = moved(kSea, {100.0 * (i + 1), i % 2 ? 15.0 : -15.0, 0}); // it swerves by 30 m
            t.learn(r);
        }
        measure("m/s at most", jump, 9, 16);
        t.learn(r);
        for (int k = 0; k < 1200; ++k) t.step(0.05, sea, 0);
        measure("m off after a minute", distance(t.motion().position, moved(*r.position, {600, 0, 0})), 0, 2);
    }},
    {"traffic", [] {
        World w;
        w.coast.load(std::string(MODEL_FOLDER) + "/coast.txt");
        w.sea.set(-1, Vec3 {5, 5, 0});
        Traffic traffic(models(), 3);
        traffic.set({36.9, -7.0, 0}, 30000, 40);
        const auto begin = std::chrono::steady_clock::now();
        int aground = 0, most = 0;
        double nearest = 1e9;
        std::map<int, int> kinds;
        for (int i = 0; i < 2 * 3600 * 4; ++i) {
            w.others.clear();
            for (const Civilian& c : traffic.ships()) w.others.push_back({c.ship->name(), c.ship->motion().position, c.ship->motion().velocity, c.ship->motion().heading, true, false});
            Surroundings around {w.ground, w.coast, w.sea, w.others};
            traffic.step(0.25, around);
            w.ground.ask(0);
            w.ground.advance(0.25);
            w.sea.advance(0.25);
            most = std::max(most, static_cast<int>(traffic.ships().size()));
            if (i % 40 != 0) continue;
            for (const Civilian& a : traffic.ships()) {
                if (a.ship->aground()) ++aground;
                for (const Civilian& b : traffic.ships())
                    if (&a != &b && a.papers.mmsi == b.papers.mmsi) check(false, "two ships with one number");
                    else if (&a != &b) nearest = std::min(nearest, distance(a.ship->motion().position, b.ship->motion().position) / (0.5 * (a.ship->model().length + b.ship->model().length)));
            }
        }
        for (const Civilian& c : traffic.ships()) ++kinds[*c.papers.type];
        const double took = std::chrono::duration<double>(std::chrono::steady_clock::now() - begin).count();
        if (verbose) for (const auto& [type, count] : kinds) std::printf("      %d x %s\n", count, aisKind(type).c_str());
        measure("ships", static_cast<double>(traffic.ships().size()), 36, 40);
        measure("ships at most", most, 38, 40);
        measure("kinds", static_cast<double>(kinds.size()), 4, 9);
        measure("aground", aground, 0, 0);
        measure("lengths between two ships at least", nearest, 1, 1e9);
        measure("ms for a second of traffic", took / 7200 * 1000, 0, 20);
        traffic.set({40.4, -3.7, 0}, 5000, 10);
        Surroundings around {w.ground, w.coast, w.sea, w.others};
        for (int i = 0; i < 1000; ++i) traffic.step(0.25, around);
        check(traffic.nowhere() && traffic.ships().empty(), "there are no ships in Madrid");
    }},
};

} // namespace

int main(int count, char** words)
{
    std::vector<std::string> wanted;
    for (int i = 1; i < count; ++i)
        if (std::strcmp(words[i], "-v") == 0) verbose = true;
        else wanted.push_back(words[i]);
    int bad = 0, ran = 0;
    for (const auto& [name, run] : kCases) {
        if (!wanted.empty() && std::find(wanted.begin(), wanted.end(), name) == wanted.end()) continue;
        failures.clear();
        ++ran;
        try {
            run();
        } catch (const std::exception& e) {
            failures.push_back(e.what());
        }
        std::printf("%s %s\n", failures.empty() ? "ok  " : "FAIL", name.c_str());
        for (const std::string& f : failures) std::printf("       %s\n", f.c_str());
        bad += failures.empty() ? 0 : 1;
    }
    if (ran == 0) std::printf("no such case\n");
    return bad > 0 || ran == 0 ? 1 : 0;
}
