#include "convert.h"

#include "sen/util/dr/dead_reckoner.h"

#include <cmath>
#include <utility>

namespace talos {

using flight::kFoot;
using flight::kKnot;

namespace {

constexpr double kDegree = 3.14159265358979323846 / 180;

} // namespace

double toRadians(double degrees) { return degrees * kDegree; }
double toDegrees(double radians) { return radians / kDegree; }

double toBearing(double radians)
{
    const double degrees = std::fmod(toDegrees(radians), 360.0);
    return degrees < 0 ? degrees + 360 : degrees;
}

flight::Side toFlight(Side side)
{
    switch (side) {
    case Side::left: return flight::Side::left;
    case Side::right: return flight::Side::right;
    case Side::shortest: break;
    }
    return flight::Side::shortest;
}

// These lists are the same on both sides, in the same order.
static_assert(static_cast<int>(Figure::cobra) + 1 == flight::kFigures);
static_assert(static_cast<int>(Exercise::highAlphaPass) + 1 == flight::kExercises);
static_assert(static_cast<int>(Tactic::identify) + 1 == flight::kTactics);
static_assert(static_cast<int>(TeamTactic::skyWriting) + 1 == flight::kTeamTactics);
static_assert(static_cast<int>(SearchPattern::sector) == static_cast<int>(flight::Search::sector));

flight::Figure toFlight(Figure figure) { return static_cast<flight::Figure>(figure); }
flight::Exercise toFlight(Exercise exercise) { return static_cast<flight::Exercise>(exercise); }
flight::Failure toFlight(Failure failure) { return static_cast<flight::Failure>(failure); }
flight::Search toFlight(SearchPattern pattern) { return static_cast<flight::Search>(pattern); }
flight::Tactic toFlight(Tactic tactic) { return static_cast<flight::Tactic>(tactic); }

flight::TeamOrder toFlight(const TeamOrder& order)
{
    flight::TeamOrder o;
    o.tactic = static_cast<flight::TeamTactic>(order.tactic);
    o.members.assign(order.members.begin(), order.members.end());
    o.rivals.assign(order.rivals.begin(), order.rivals.end());
    o.charge = order.charge;
    if (order.hasPoint) o.point = flight::GeoPoint{order.latitudeDeg, order.longitudeDeg, 0};
    o.heading = toRadians(order.headingDeg);
    if (order.sizeKm > 0) o.size = order.sizeKm * 1000;
    o.text = order.text;
    return o;
}

flight::Weather toFlight(const Weather& weather)
{
    // The wind is named after where it comes from.
    const double speed = weather.windKt * kKnot;
    const double from = toRadians(weather.windFromDeg);
    return {{-speed * std::cos(from), -speed * std::sin(from), 0}, weather.turbulence};
}

flight::Start toFlight(const Start& start, const flight::Model& model)
{
    flight::Start s;
    s.position = {start.latitudeDeg, start.longitudeDeg, start.altitudeFt * kFoot};
    s.heading = toRadians(start.headingDeg);
    s.calibrated = start.speedKt > 0 ? start.speedKt * kKnot : model.cruiseSpeed;
    return s;
}

ModelInfo describe(const flight::Model& m)
{
    ModelInfo info;
    info.id = m.id;
    info.name = m.name;
    info.category = m.category;
    info.minSpeedKt = std::round(m.minSpeed / kKnot);
    info.maxSpeedKt = std::round(m.maxSpeed / kKnot);
    info.cruiseSpeedKt = std::round(m.cruiseSpeed / kKnot);
    info.cruiseAltitudeFt = std::round(m.cruiseAltitude / kFoot);
    info.ceilingFt = std::round(m.ceiling / kFoot);
    info.maxLoadG = m.maxLoad;
    info.aerobatic = m.aerobatic;
    info.engines = static_cast<u32>(m.engines);
    info.radarKm = m.radar.range / 1000;
    info.radarSideDeg = toDegrees(m.radar.side);
    info.radarSweepS = m.radar.sweep;
    info.jammer = m.jammer.burnThrough > 0;
    for (const flight::Failure f : flight::Systems::possible(m)) info.failures.push_back(static_cast<Failure>(f));
    return info;
}

AirportInfo describe(const flight::Airport& airport, const flight::GeoPoint& from)
{
    AirportInfo info;
    info.code = airport.code;
    info.name = airport.name;
    const flight::GeoPoint at = airport.position();
    info.latitudeDeg = at.lat;
    info.longitudeDeg = at.lon;
    info.elevationFt = std::round(at.alt / kFoot);
    info.distanceKm = std::round(flight::distance(from, at) / 100) / 10;
    for (const flight::Runway& r : airport.runways) info.runways.push_back({r.name, std::round(toBearing(r.heading())), std::round(r.length()), r.paved});
    return info;
}

Instruments readInstruments(const flight::Aircraft& aircraft)
{
    const flight::State& s = aircraft.state();
    const flight::Controls& c = aircraft.controls();
    Instruments i;
    i.latitudeDeg = s.position.lat;
    i.longitudeDeg = s.position.lon;
    i.altitudeFt = s.position.alt / kFoot;
    i.heightFt = s.heightAboveGround / kFoot;
    i.headingDeg = toBearing(s.heading);
    i.trackDeg = toBearing(std::atan2(s.velocity.y, s.velocity.x));
    i.rollDeg = toDegrees(s.roll);
    i.pitchDeg = toDegrees(s.pitch);
    i.speedKt = s.calibrated / kKnot;
    i.trueSpeedKt = s.airspeed / kKnot;
    i.groundSpeedKt = std::hypot(s.velocity.x, s.velocity.y) / kKnot;
    i.mach = s.mach;
    i.verticalFpm = -s.velocity.z / kFoot * 60;
    i.loadG = s.load;
    i.angleOfAttackDeg = toDegrees(s.alpha);
    i.sideslipDeg = toDegrees(s.beta);
    i.fuelKg = s.fuel;
    i.fuelPercent = s.fuelCapacity > 0 ? 100 * s.fuel / s.fuelCapacity : 0;
    for (const flight::EngineState& e : s.engines) i.afterburner = i.afterburner || e.afterburner;
    i.stickRoll = c.aileron;
    i.stickPitch = c.elevator;
    i.rudder = c.rudder;
    i.throttle = c.throttle;
    i.speedbrake = c.speedbrake;
    return i;
}

TroubleList readTroubles(const flight::Systems& systems)
{
    TroubleList list;
    for (const flight::Trouble& t : systems.troubles()) {
        Trouble trouble;
        trouble.failure = static_cast<Failure>(t.failure);
        trouble.engine = static_cast<u32>(t.engine + 1);
        trouble.burning = t.burning;
        list.push_back(trouble);
    }
    return list;
}

Mission readMission(const flight::Pilot& pilot)
{
    Mission m;
    m.task = pilot.task();
    m.phase = pilot.phase();
    m.leader = pilot.leader();
    m.chasing = pilot.chasing();
    m.avoiding = pilot.avoiding();
    if (const flight::Runway* runway = pilot.runway()) m.runway = runway->label();
    m.onGround = pilot.onGround();
    m.targetAltitudeFt = std::round(pilot.targetAltitude() / kFoot);
    m.targetSpeedKt = std::round(pilot.targetSpeed() / kKnot);
    const std::optional<double> heading = pilot.targetHeading();
    m.targetHeadingDeg = heading ? std::round(toBearing(*heading)) : -1;
    for (const flight::Waypoint& w : pilot.route()) {
        Waypoint p;
        p.latitudeDeg = w.position.lat;
        p.longitudeDeg = w.position.lon;
        p.altitudeFt = w.hasAltitude ? w.position.alt / kFoot : 0;
        p.speedKt = w.speed ? *w.speed / kKnot : 0;
        m.route.push_back(p);
    }
    m.nextWaypoint = static_cast<u32>(pilot.nextWaypoint());
    return m;
}

Reply toReply(const flight::Reply& reply) { return {reply.accepted, reply.message}; }

rpr::SpatialVariantStruct spatialOf(const Motion& m, double late)
{
    namespace dr = sen::util;
    dr::GeodeticSituation g;
    g.worldLocation = {m.position.lat, m.position.lon, m.position.alt};
    g.orientation = {static_cast<f32>(m.heading), static_cast<f32>(m.pitch), static_cast<f32>(m.roll)};
    g.velocityVector = {static_cast<f32>(m.velocity.x), static_cast<f32>(m.velocity.y), static_cast<f32>(m.velocity.z)};
    g.angularVelocity = {static_cast<f32>(m.rates.x), static_cast<f32>(m.rates.y), static_cast<f32>(m.rates.z)};
    g.accelerationVector = {static_cast<f32>(m.acceleration.x), static_cast<f32>(m.acceleration.y), static_cast<f32>(m.acceleration.z)};
    const dr::Situation then = dr::impl::toSituation(g);
    const dr::Situation now = dr::drRvw(then, then.timeStamp + sen::Duration(std::chrono::nanoseconds(std::llround(late * 1e9))));

    rpr::SpatialRVStruct s;
    s.worldLocation = dr::impl::toRpr<rpr::WorldLocationStruct>(now.worldLocation);
    s.orientation = dr::impl::toRpr<rpr::OrientationStruct>(now.orientation);
    s.velocityVector = velocityOf(m.velocity + m.acceleration * late, m.position); // drRvw leaves it as it was
    s.accelerationVector = dr::impl::toRpr<rpr::AccelerationVectorStruct>(now.accelerationVector);
    s.angularVelocity = dr::impl::toRpr<rpr::AngularVelocityVectorStruct>(now.angularVelocity);
    return rpr::SpatialVariantStruct {std::in_place_index<static_cast<std::size_t>(dr::SpatialAlgorithm::drRVW)>, s};
}

rpr::WorldLocationStruct locationOf(const flight::GeoPoint& position)
{
    const auto at = sen::util::impl::toEcef(sen::util::GeodeticWorldLocation {position.lat, position.lon, position.alt});
    rpr::WorldLocationStruct location;
    location.x = at.x.get();
    location.y = at.y.get();
    location.z = at.z.get();
    return location;
}

rpr::VelocityVectorStruct velocityOf(const flight::Vec3& velocity, const flight::GeoPoint& position)
{
    const auto speed = sen::util::impl::nedToEcef(
        sen::util::Velocity {static_cast<f32>(velocity.x), static_cast<f32>(velocity.y), static_cast<f32>(velocity.z)},
        sen::util::GeodeticWorldLocation {position.lat, position.lon, position.alt});
    rpr::VelocityVectorStruct v;
    v.xVelocity = speed.x.get();
    v.yVelocity = speed.y.get();
    v.zVelocity = speed.z.get();
    return v;
}

Sensors readSensors(const flight::SensorPicture& picture)
{
    // Rounded, as every change goes over the network.
    const auto whole = [](double bearing) { return std::fmod(std::round(toBearing(bearing)), 360); };
    Sensors now;
    now.radar = static_cast<RadarMode>(picture.mode);
    now.target = picture.target;
    now.jammer = picture.jammer;
    for (const flight::Echo& e : picture.echoes)
        now.contacts.push_back({e.name, static_cast<Team>(e.team), e.position.lat, e.position.lon, std::round(e.position.alt / kFoot), std::floor(e.age)});
    for (const flight::Warning& w : picture.warnings) now.warnings.push_back({w.from, whole(w.bearing), w.locked});
    for (const double bearing : picture.noise) now.jammedFrom.push_back(whole(bearing));
    return now;
}

rpr::EntityIdentifierStruct identifier(std::uint16_t number)
{
    rpr::EntityIdentifierStruct id;
    id.federateIdentifier.siteID = 1;
    id.federateIdentifier.applicationID = 1;
    id.entityNumber = number;
    return id;
}

} // namespace talos
