#include "surface_unit.h"

#include "convert.h"

#include <cmath>

namespace talos {

using flight::kDeg;
using flight::kFoot;
using flight::kKnot;

namespace {

const char* textOf(surface::Task task)
{
    switch (task) {
    case surface::Task::stopped: return "stopped";
    case surface::Task::course: return "course";
    case surface::Task::route: return "route";
    case surface::Task::follow: return "follow";
    case surface::Task::hold: return "hold";
    case surface::Task::anchor: return "anchor";
    }
    return "";
}

// These enums are in the same order on both sides.
static_assert(static_cast<int>(SurfaceFailure::brakeFailure) + 1 == surface::kFailures);

} // namespace

SurfaceModel describe(const surface::Model& m)
{
    SurfaceModel info;
    info.id = m.id;
    info.name = m.name;
    info.category = m.category;
    info.shape = m.shape;
    info.kind = m.vessel ? SurfaceKind::ship : SurfaceKind::vehicle;
    info.maxSpeedKt = m.maxSpeed() / kKnot;
    info.cruiseSpeedKt = m.cruiseSpeed() / kKnot;
    info.lengthM = m.length;
    info.beamM = m.beam;
    info.heightM = m.height;
    info.engines = static_cast<u32>(m.vessel ? m.ship.shafts : 1);
    info.swims = m.car.swims > 0;
    info.turret = m.turret;
    info.hatch = m.hatch;
    for (const surface::Failure f : m.failures()) info.failures.push_back(static_cast<SurfaceFailure>(f));
    return info;
}

SurfaceUnitImpl::SurfaceUnitImpl(std::unique_ptr<surface::Unit> unit, Team team, std::uint16_t number, const surface::Coast& coast, std::function<std::string()> whyNot,
                                 std::function<bool(const std::string&)> isThere)
    : SurfaceUnitBase(unit->name()), unit_(std::move(unit)),
      entity_(makeEntity(unit_->name(), unit_->model().dis, unit_->model().vessel, unit_->name(), team, number)), coast_(coast), whyNot_(std::move(whyNot)), isThere_(std::move(isThere))
{
    const surface::Model& m = unit_->model();
    setNextModel(describe(m));
    setNextTeam(team);
    if (m.vessel) papers_ = surface::papersFor(m, 9000000u + number, unit_->name(), "");
    ais_ = m.vessel && m.ship.aisType != 0 && m.ship.aisType != 35; // naval ships only when told
    show(true, true);
}

void SurfaceUnitImpl::show(bool track, bool gauges)
{
    const surface::Motion& m = unit_->motion();
    entity_->place(m);
    for (const std::string& text : unit_->takeNews()) news(text);
    if (track) {
        entity_->show(*unit_);
        SurfaceTrack t;
        t.latitudeDeg = m.position.lat;
        t.longitudeDeg = m.position.lon;
        t.altitudeFt = m.position.alt / kFoot;
        t.headingDeg = toBearing(m.heading);
        t.pitchDeg = toDegrees(m.pitch);
        t.rollDeg = toDegrees(m.roll);
        t.speedKt = std::hypot(m.velocity.x, m.velocity.y) / kKnot;
        t.turretDeg = toDegrees(unit_->turret());
        t.gunDeg = toDegrees(unit_->gun());
        setNextTrack(t);
        showDuty();
    }
    if (!gauges) return;
    SystemGaugeList list;
    for (const surface::Gauge& g : unit_->gauges()) list.push_back({g.system, g.name, g.value, g.unit, static_cast<GaugeLevel>(g.level)});
    setNextGauges(list);
    SurfaceTroubleList troubles;
    for (const surface::Trouble& t : unit_->troubles()) troubles.push_back({static_cast<SurfaceFailure>(t.failure), static_cast<u32>(t.engine + 1), t.burning});
    setNextTroubles(troubles);
}

void SurfaceUnitImpl::showDuty()
{
    SurfaceDuty d;
    d.task = textOf(unit_->task());
    d.phase = unit_->phase();
    d.leader = unit_->leader();
    d.avoiding = unit_->avoiding();
    // In steps, as it is sent with each change.
    d.targetHeadingDeg = std::fmod(std::round(toBearing(unit_->wantedHeading())), 360);
    d.targetSpeedKt = std::round(unit_->wantedSpeed() / kKnot);
    for (const flight::GeoPoint& p : unit_->route()) d.route.push_back({p.lat, p.lon});
    d.nextPoint = static_cast<u32>(unit_->next());
    d.lights = static_cast<SurfaceLights>(unit_->lights());
    d.hatchOpen = unit_->hatchOpen();
    d.ais = ais_;
    d.fuelPercent = std::round(100 * unit_->fuel() / unit_->fuelCapacity());
    d.damagePercent = std::round(100 * unit_->damage());
    setNextDuty(d);
}

Reply SurfaceUnitImpl::tell(std::initializer_list<double> numbers, const std::function<surface::Reply()>& order)
{
    if (retired_) return {false, "it is gone"};
    if (const std::string why = whyNot_(); !why.empty()) return {false, why};
    for (const double n : numbers)
        if (!std::isfinite(n)) return {false, "that is not a number"};
    const surface::Reply reply = order();
    return {reply.accepted, reply.message};
}

namespace {
bool onMap(double lat, double lon) { return std::abs(lat) <= 85 && std::abs(lon) <= 180; }
} // namespace

Reply SurfaceUnitImpl::steerImpl(f64 headingDeg, f64 speedKt)
{
    return tell({headingDeg, speedKt}, [&] { return unit_->steer(headingDeg * kDeg, speedKt * kKnot); });
}

Reply SurfaceUnitImpl::setSpeedImpl(f64 speedKt)
{
    return tell({speedKt}, [&] { return unit_->setSpeed(speedKt * kKnot); });
}

Reply SurfaceUnitImpl::followRouteImpl(const SurfaceRoute& route, bool repeat)
{
    return tell({}, [&]() -> surface::Reply {
        if (route.size() > 1000) return {false, "a route can have 1000 points"};
        std::vector<flight::GeoPoint> points;
        for (const SurfacePoint& p : route) {
            if (!onMap(p.latitudeDeg, p.longitudeDeg)) return {false, "that is not a position on the map"}; // also for what is not a number
            points.push_back({p.latitudeDeg, p.longitudeDeg, 0});
        }
        return unit_->followRoute(std::move(points), repeat, coast_);
    });
}

Reply SurfaceUnitImpl::followImpl(const std::string& leader, f64 rightM, f64 behindM)
{
    return tell({rightM, behindM}, [&]() -> surface::Reply {
        if (!isThere_(leader)) return {false, "there is no ship or vehicle called " + leader};
        return unit_->follow(leader, rightM, behindM);
    });
}

Reply SurfaceUnitImpl::holdPositionImpl(f64 latitudeDeg, f64 longitudeDeg)
{
    return tell({latitudeDeg, longitudeDeg}, [&]() -> surface::Reply {
        if (!onMap(latitudeDeg, longitudeDeg)) return {false, "that is not a position on the map"};
        return unit_->hold({latitudeDeg, longitudeDeg, 0}, coast_);
    });
}

Reply SurfaceUnitImpl::anchorImpl() { return tell({}, [&] { return unit_->anchor(); }); }
Reply SurfaceUnitImpl::stopImpl() { return tell({}, [&] { return unit_->stop(); }); }

Reply SurfaceUnitImpl::aimImpl(f64 bearingDeg, f64 elevationDeg)
{
    return tell({bearingDeg, elevationDeg}, [&] { return unit_->aim(bearingDeg * kDeg, elevationDeg * kDeg); });
}

Reply SurfaceUnitImpl::stowImpl() { return tell({}, [&] { return unit_->stow(); }); }
Reply SurfaceUnitImpl::setLightsImpl(const SurfaceLights& lights) { return tell({}, [&] { return unit_->setLights(static_cast<surface::Lights>(lights)); }); }
Reply SurfaceUnitImpl::openHatchImpl(bool open) { return tell({}, [&] { return unit_->openHatch(open); }); }

Reply SurfaceUnitImpl::setAisImpl(bool on)
{
    return tell({}, [&]() -> surface::Reply {
        if (!unit_->model().vessel) return {false, "only ships have AIS"};
        ais_ = on;
        return {true, on ? "AIS on" : "AIS off"};
    });
}

Reply SurfaceUnitImpl::failImpl(const SurfaceFailure& failure, u32 engine)
{
    return tell({}, [&]() -> surface::Reply {
        if (static_cast<int>(failure) >= surface::kFailures || engine > 100) return {false, "there is no such failure"};
        return unit_->fail(static_cast<surface::Failure>(failure), static_cast<int>(engine) - 1);
    });
}

Reply SurfaceUnitImpl::repairImpl() { return tell({}, [&] { return unit_->repair(); }); }

} // namespace talos
