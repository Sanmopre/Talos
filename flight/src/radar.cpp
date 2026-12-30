#include "flight/radar.h"

#include <algorithm>
#include <cstdio>
#include <utility>

namespace flight {

namespace {

constexpr double kUsual = 5;            // m2, for which the ranges of radars are given
constexpr double kStrength = 90000;     // m, the range of the radar for which the burn-through of jammers is given
constexpr double kMainLobe = 3 * kDeg;  // to each side of where a radar looks. Noise from elsewhere gets in too, but
constexpr double kSideLobe = 0.003;     // only so much of it.
constexpr double kHeard = 2;            // a radar is heard from this many times its range: its way is one way
constexpr double kMemory = 2.5;         // sweeps that somebody is remembered for who is not seen any more
constexpr double kLetGo = 3;            // s without an echo until a lock is lost
constexpr double kAgain = 15;           // s of silence after which the same warning is worth telling once more
constexpr double kPeriod = 2;           // s, how often lines of sight are looked at
constexpr double kNear = 100;           // m. Closer than this nothing is worked out.

double elevation(const Vec3& way) { return std::atan2(-way.z, std::hypot(way.x, way.y)); }
double bearingOf(const Vec3& way) { return wrap2Pi(std::atan2(way.y, way.x)); }

bool isIn(const std::vector<std::string>& list, const std::string& name) { return std::find(list.begin(), list.end(), name) != list.end(); }

// Whether `way`, from who carries the beam, goes through its field.
bool covers(const RadarBeam& beam, const Body& host, const Vec3& way)
{
    const double up = elevation(way);
    return std::abs(wrapPi(bearingOf(way) - host.heading - beam.centre)) <= beam.side && up >= beam.low && up <= beam.high;
}

std::string degreesText(double bearing)
{
    char text[8];
    std::snprintf(text, sizeof text, "%03d", int(std::lround(bearing / kDeg)) % 360);
    return text;
}

} // namespace

void Radars::add(const std::string& name, const RadarModel& radar, const JammerModel& jammer)
{
    Set& set = sets_[name] = {};
    set.radar = radar;
    set.jammer = jammer;
}

std::string Radars::use(const std::string& name, RadarMode mode, const std::string& target)
{
    Set& set = sets_.at(name);
    if (set.radar.range <= 0) return "this aircraft has no radar";
    if (mode == RadarMode::track) {
        const auto& echoes = set.picture.echoes;
        if (std::none_of(echoes.begin(), echoes.end(), [&](const Echo& e) { return e.name == target; })) return "the radar does not see " + target;
    }
    if (mode == RadarMode::off) set.picture.echoes.clear(), set.picture.noise.clear(), set.jammed = false;
    set.picture.mode = mode;
    set.picture.target = mode == RadarMode::track ? target : "";
    set.lost = 0;
    return {};
}

std::string Radars::jam(const std::string& name, bool on)
{
    Set& set = sets_.at(name);
    if (set.jammer.burnThrough <= 0) return "this aircraft has no jammer";
    set.picture.jammer = on;
    return {};
}

void Radars::advance(double seconds, const std::vector<Body>& everybody, const std::vector<RadarBeam>& otherRadars, const std::vector<JammerBeam>& otherJammers, Sight& sight)
{
    Bodies bodies;
    for (const Body& b : everybody) bodies[b.name] = &b;
    const auto body = [&](const std::string& name) { const auto it = bodies.find(name); return it == bodies.end() ? nullptr : it->second; };

    radars_.clear();
    for (const auto& [name, set] : sets_) {
        if (set.picture.mode == RadarMode::off || !body(name)) continue;
        RadarBeam& beam = radars_.emplace_back();
        beam.id = radarBeam(name), beam.host = name;
        beam.range = set.radar.range, beam.side = set.radar.side, beam.low = -set.radar.up, beam.high = set.radar.up;
        if (set.picture.mode == RadarMode::track) beam.tracks = {set.picture.target};
    }
    std::vector<RadarBeam> beams = radars_;
    beams.insert(beams.end(), otherRadars.begin(), otherRadars.end());

    for (auto& [name, set] : sets_)
        if (const Body* own = body(name)) listen(name, set, *own, seconds, bodies, beams, sight);

    // A jammer works against the radars that it hears, but not against those of its own side.
    jammers_.clear();
    for (const auto& [name, set] : sets_) {
        const Body* own = body(name);
        if (!set.picture.jammer || !own) continue;
        JammerBeam& jammer = jammers_.emplace_back();
        jammer.id = jammerBeam(name), jammer.host = name, jammer.burnThrough = set.jammer.burnThrough;
        for (const RadarBeam& beam : beams) {
            const Body* host = body(beam.host);
            if (!host || host == own || (host->team != 0 && host->team == own->team)) continue;
            const Vec3 way = offsetNed(host->position, own->position);
            if (norm(way) > kHeard * beam.range || !covers(beam, *host, way)) continue;
            sight.need(name, own->position, beam.host, host->position, kPeriod);
            if (sight.clear(name, beam.host)) jammer.against.push_back(beam.id);
        }
    }
    std::vector<JammerBeam> jammers = jammers_;
    jammers.insert(jammers.end(), otherJammers.begin(), otherJammers.end());

    for (auto& [name, set] : sets_)
        if (const Body* own = body(name); own && set.picture.mode != RadarMode::off) look(name, set, *own, seconds, bodies, jammers, sight);
}

void Radars::look(const std::string& name, Set& set, const Body& own, double seconds, const Bodies& bodies, const std::vector<JammerBeam>& jammers, Sight& sight)
{
    SensorPicture& p = set.picture;
    const RadarModel& radar = set.radar;
    const std::string id = radarBeam(name);

    // Who makes noise here, and from where.
    struct Noise { Vec3 way; double range, burn; };
    std::vector<Noise> noises;
    p.noise.clear();
    for (const JammerBeam& j : jammers) {
        const auto host = bodies.find(j.host);
        if (host == bodies.end() || j.host == name || j.burnThrough <= 0 || !(j.everybody || isIn(j.against, id))) continue;
        sight.need(name, own.position, j.host, host->second->position, kPeriod);
        if (!sight.clear(name, j.host)) continue;
        const Vec3 way = offsetNed(own.position, host->second->position);
        noises.push_back({way, std::max(kNear, norm(way)), j.burnThrough});
        if (std::abs(wrapPi(bearingOf(way) - own.heading)) <= radar.side) p.noise.push_back(bearingOf(way));
    }
    set.quiet = p.noise.empty() ? set.quiet + seconds : 0;
    if (!p.noise.empty() && !std::exchange(set.jammed, true)) say(name, "my radar is jammed from " + degreesText(p.noise.front()));
    if (set.quiet > kAgain) set.jammed = false;

    // Where the beam goes in this step: from one side to the other and back, or it stays on somebody.
    const auto at = [&](double phase) { return radar.side * (phase <= 1 ? 2 * phase - 1 : 3 - 2 * phase); };
    const double before = at(set.phase);
    double after = before;
    bool turned = false; // came to one side in this step
    if (p.mode == RadarMode::search) {
        const double next = set.phase + seconds / radar.sweep;
        turned = std::floor(next) != std::floor(set.phase);
        set.phase = std::fmod(next, 2);
        after = at(set.phase);
    }
    const double left = std::min({before, after, turned && before < 0 ? -radar.side : before, turned && after < 0 ? -radar.side : after});
    const double right = std::max({before, after, turned && before > 0 ? radar.side : before, turned && after > 0 ? radar.side : after});

    for (Echo& e : p.echoes) e.age += seconds;
    set.lost += seconds;
    for (const auto& [other, body] : bodies) {
        if (other == name || (p.mode == RadarMode::track && other != p.target)) continue;
        const Vec3 way = offsetNed(own.position, body->position);
        const double away = std::max(kNear, norm(way)), up = elevation(way), aside = wrapPi(bearingOf(way) - own.heading);
        const double farthest = radar.range * std::pow(body->size / kUsual, 0.25);
        if (away > farthest || std::abs(up) > radar.up || std::abs(aside) > radar.side) continue;
        // Asked about as soon as it could be seen, so that the answer is there when the beam comes by.
        sight.need(name, own.position, other, body->position, kPeriod);
        if (p.mode == RadarMode::search && (aside < left || aside > right)) continue;
        if (!sight.clear(name, other)) continue;
        // How strong noise is against its echo: 1 is as strong. The receiver's own noise is as strong at its range.
        double drowned = std::pow(away / farthest, 4);
        const Vec3 there = normalized(way);
        for (const Noise& n : noises) {
            const double lobe = std::acos(clamp(dot(there, normalized(n.way)), -1, 1)) < kMainLobe ? 1 : kSideLobe;
            drowned += lobe * std::pow(away, 4) * (kUsual / body->size) * std::pow(kStrength / radar.range, 4) / std::pow(n.burn * n.range, 2);
        }
        if (drowned > 1) continue;
        auto it = std::find_if(p.echoes.begin(), p.echoes.end(), [&](const Echo& e) { return e.name == other; });
        if (it == p.echoes.end()) {
            it = p.echoes.insert(p.echoes.end(), Echo{});
            if (body->team != own.team && body->team != 0) {
                char text[48];
                std::snprintf(text, sizeof text, ", bearing %s, %.0f km", degreesText(bearingOf(way)).c_str(), away / 1000);
                say(name, "radar contact, " + other + text);
            }
        }
        *it = {other, body->team, body->position, 0, p.mode == RadarMode::track};
        if (p.mode == RadarMode::track) set.lost = 0, after = aside;
    }
    p.beam = after;
    const double kept = p.mode == RadarMode::track ? kLetGo : kMemory * radar.sweep;
    p.echoes.erase(std::remove_if(p.echoes.begin(), p.echoes.end(), [&](const Echo& e) { return e.age > kept || bodies.count(e.name) == 0; }), p.echoes.end());
    if (p.mode == RadarMode::track && (set.lost > kLetGo || bodies.count(p.target) == 0)) {
        say(name, "lost the radar lock on " + p.target + ", searching");
        p.mode = RadarMode::search;
        p.target.clear();
    }
    for (Echo& e : p.echoes) e.locked = p.mode == RadarMode::track;
}

void Radars::listen(const std::string& name, Set& set, const Body& own, double seconds, const Bodies& bodies, const std::vector<RadarBeam>& beams, Sight& sight)
{
    set.picture.warnings.clear();
    for (auto& [_, since] : set.warned) since += seconds;
    if (own.listens)
        for (const RadarBeam& beam : beams) {
            const auto host = bodies.find(beam.host);
            if (host == bodies.end() || beam.host == name) continue;
            const Vec3 way = offsetNed(host->second->position, own.position);
            if (norm(way) > kHeard * beam.range || !covers(beam, *host->second, way)) continue;
            // While it stays on somebody else it is not heard here.
            const bool locked = isIn(beam.tracks, name);
            if (!locked && !beam.tracks.empty()) continue;
            sight.need(name, own.position, beam.host, host->second->position, kPeriod);
            if (!sight.clear(name, beam.host)) continue;
            const double bearing = bearingOf(-way);
            set.picture.warnings.push_back({beam.host, bearing, locked});
            if (!locked) continue;
            const auto [it, fresh] = set.warned.try_emplace(beam.host, 0);
            if (fresh || it->second > kAgain) say(name, beam.host + " has its radar locked on me, from " + degreesText(bearing));
            it->second = 0;
        }
}

} // namespace flight
