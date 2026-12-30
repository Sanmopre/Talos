#include "ais_feed.h"
#include "convert.h"
#include "surface_unit.h"

#include "stl/talos/surface.stl.h"
#include "stl/talos/talos.stl.h"

#include "surface/traffic.h"
#include "surface/vehicle.h"
#include "surface/vessel.h"

#include "ais/ais.xml.h"
#include "ig_interface/request_manager.stl.h"

#include "sen/core/obj/subscription.h"
#include "sen/kernel/component_api.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <map>
#include <optional>
#include <set>
#include <spdlog/logger.h>
#include <stdexcept>

namespace talos {

using flight::GeoPoint;
using flight::kDeg;
using flight::kKnot;

namespace {

constexpr double kLongestStep = 0.5;    // s, as for the aircraft
constexpr double kTrackPeriod = 0.05;   // s, for the page
constexpr double kGaugePeriod = 0.5;    // s
constexpr double kTrafficPeriod = 0.1;  // s
constexpr double kShowTraffic = 0.25;   // s; civilian ships are slow, and there are many
constexpr double kStaticEvery = 360;    // s, for who a ship is
constexpr double kReturn = 0.5;         // s after a recording, so that everybody has seen its ships leave
constexpr u32 kMostTraffic = 150;
constexpr std::size_t kMostHeard = 300;
constexpr std::size_t kMostUnits = 200;
constexpr const char* kAway = "a recording is playing, and the ships and vehicles wait until it is over";

bool isName(const std::string& name)
{
    return !name.empty() && name.size() <= 64 && std::isalpha(static_cast<unsigned char>(name.front())) &&
           std::all_of(name.begin(), name.end(), [](unsigned char c) { return std::isalnum(c) || c == '_' || c == '-'; });
}

surface::Soil soilOf(ig_interface::Material material)
{
    using M = ig_interface::Material;
    switch (material) {
    case M::water: return surface::Soil::water;
    case M::asphalt: case M::concrete: case M::cement: case M::brick: case M::steel: case M::metal: return surface::Soil::paved;
    case M::sand: case M::mud: case M::snow: case M::clay: return surface::Soil::soft;
    case M::unknown: return surface::Soil::unknown;
    default: return surface::Soil::firm;
    }
}

class AisRadio final : public ais::AisEventSourceBase<> {
    SEN_NOCOPY_NOMOVE(AisRadio)

public:
    using AisEventSourceBase::AisEventSourceBase;
    ~AisRadio() override = default;

    // Where a ship is. status: of the navigation, as AIS has it
    void tellPlace(const surface::AisReport& papers, const surface::Motion& m, int status)
    {
        const double course = std::atan2(m.velocity.y, m.velocity.x);
        const netn::GeodeticLocation at {m.position.lat, m.position.lon};
        const auto now = std::chrono::duration_cast<std::chrono::seconds>(std::chrono::system_clock::now().time_since_epoch()).count();
        aisMessage1({}, netn::MsgIdEnumType::msg1, static_cast<i32>(papers.mmsi), static_cast<netn::NavigationStatusEnumType>(status), static_cast<f32>(m.rates.z / kDeg),
                    rpr::VelocityMeterPerSecondFloat32(static_cast<f32>(std::hypot(m.velocity.x, m.velocity.y))), at, static_cast<f32>(toBearing(course)), static_cast<f32>(toBearing(m.heading)),
                    static_cast<i64>(now), netn::ManeuverIndicatorEnumType::notAvailable);
    }

    // Who it is.
    void tellPapers(const surface::AisReport& p)
    {
        const auto metres = [](const std::optional<double>& v) { return v ? rpr::MaybeLengthMeterFloat32(rpr::LengthMeterFloat32(static_cast<f32>(*v))) : rpr::MaybeLengthMeterFloat32 {}; };
        aisMessage5({}, netn::MsgIdEnumType::msg5, static_cast<i32>(p.mmsi), p.callsign.value_or(""), p.name.value_or(""), static_cast<u8>(p.type.value_or(0)), metres(p.bow), metres(p.stern),
                    metres(p.port), metres(p.starboard), {}, {}, p.draught ? hla::MaybeF32(static_cast<f32>(*p.draught)) : hla::MaybeF32 {},
                    p.destination ? hla::MaybeString(*p.destination) : hla::MaybeString {});
    }
};

class AisShipImpl final : public AisShipBase {
    SEN_NOCOPY_NOMOVE(AisShipImpl)

public:
    using AisShipBase::AisShipBase;
    ~AisShipImpl() override = default;

    void show(const surface::AisReport& r, const std::string& shape, bool real)
    {
        AisData d;
        d.mmsi = r.mmsi;
        d.name = r.name.value_or("");
        d.callsign = r.callsign.value_or("");
        d.imo = r.imo.value_or(0);
        d.shipType = static_cast<u32>(r.type.value_or(0));
        d.kind = surface::aisKind(r.type.value_or(0));
        d.shape = shape;
        d.destination = r.destination.value_or("");
        d.status = static_cast<u32>(r.status.value_or(15));
        d.lengthM = r.bow.value_or(0) + r.stern.value_or(0);
        d.beamM = r.port.value_or(0) + r.starboard.value_or(0);
        d.draughtM = r.draught.value_or(0);
        d.real = real;
        setNextData(d);
    }
};

} // namespace

// Runs the ships and the ground vehicles in step with the clock of sen and puts them on their buses.
class SurfaceManagerImpl final : public SurfaceManagerBase {
    SEN_NOCOPY_NOMOVE(SurfaceManagerImpl)

public:
    using SurfaceManagerBase::SurfaceManagerBase;
    ~SurfaceManagerImpl() override = default;

    void registered(sen::kernel::RegistrationApi& api) override
    {
        log_ = api.getOrCreateLogger("talos");
        if (getSurfaceBus() == getEntityBus()) throw std::runtime_error("surfaceBus and entityBus have to be different buses"); // twins with the same name
        const double most = getTerrainQuestionsPerSecond();
        if (!(most >= 0 && most <= 5000)) throw std::runtime_error("terrainQuestionsPerSecond of surfaceManager has to be between 0 and 5000");
    }

    void update(sen::kernel::RunApi& api) override
    {
        if (!entityBus_) return open(api);
        const sen::TimeStamp now = api.getTime();
        const double passed = time_ ? std::clamp((now - *time_).toSeconds(), 0.0, kLongestStep) : 0;
        time_ = now;
        stepAside(passed);
        hear(passed);
        if (away_) return;

        look();
        askGround(passed);
        readWeather(passed);
        surface::Surroundings around {ground_, coast_, sea_, others_};
        for (auto& [name, unit] : units_) unit->unit().step(passed, around);
        ground_.advance(passed);
        sea_.advance(passed);
        if ((sinceTraffic_ += passed) >= kTrafficPeriod) {
            traffic_->step(sinceTraffic_, around);
            for (auto& [mmsi, heard] : heard_) heard.track.step(sinceTraffic_, sea_, ground_.sea(heard.track.motion().position).value_or(0));
            sinceTraffic_ = 0;
        }

        const bool track = due(sinceTrack_, passed, kTrackPeriod), gauges = due(sinceGauges_, passed, kGaugePeriod);
        for (auto it = units_.begin(); it != units_.end();) {
            it->second->show(track, gauges);
            if (it->second->unit().lost()) {
                tellNews(it->first + " has sunk");
                it = withdraw(it);
            } else ++it;
        }
        if (due(sinceShown_, passed, kShowTraffic)) showCivilians();
        talk(passed);
    }

protected:
    Reply spawnImpl(const SurfaceStart& start) override
    {
        if (const char* why = busy()) return {false, why};
        const auto model = std::find_if(shapes_.begin(), shapes_.end(), [&](const surface::Model& m) { return m.id == start.model; });
        if (model == shapes_.end()) return {false, "there is no model '" + start.model + "' of a ship or a vehicle"};
        if (!isName(start.name)) return {false, "a name begins with a letter and has only letters, digits, _ and -"};
        if (taken(start.name)) return {false, "there already is something called " + start.name};
        if (units_.size() >= kMostUnits) return {false, "there can be " + std::to_string(kMostUnits) + " ships and vehicles"};
        if (!(std::abs(start.latitudeDeg) <= 85 && std::abs(start.longitudeDeg) <= 180)) return {false, "that is not a position on the map"};
        if (!std::isfinite(start.headingDeg) || !(start.speedKt >= 0 && start.speedKt < 200)) return {false, "that is not a heading and a speed"};
        GeoPoint at {start.latitudeDeg, start.longitudeDeg, 0};
        if (model->vessel && !coast_.navigable(at)) return {false, "that place is on land"};
        if (!model->vessel && !coast_.land(at) && coast_.away(at, 3000) > 1500) return {false, "that place is at sea"};
        for (const surface::Other& o : others_)
            if (o.atSea == model->vessel && flight::distance(o.position, at) < model->length) return {false, o.name + " is there already"};
        at.alt = (model->vessel ? ground_.sea(at) : ground_.height(at)).value_or(0);

        const std::uint16_t number = nextNumber();
        std::unique_ptr<surface::Unit> made;
        if (model->vessel) {
            auto ship = std::make_unique<surface::Vessel>(start.name, *model, at, start.headingDeg * kDeg, number);
            if (start.speedKt > 0) {
                ship->startAt(start.speedKt * kKnot);
                ship->steer(start.headingDeg * kDeg, start.speedKt * kKnot);
            }
            made = std::move(ship);
        } else made = std::make_unique<surface::Vehicle>(start.name, *model, at, start.headingDeg * kDeg, number);
        auto unit = std::make_shared<SurfaceUnitImpl>(std::move(made), start.team, number, coast_, [this] { return std::string(away_ ? kAway : ""); }, [this](const std::string& name) {
            return std::any_of(others_.begin(), others_.end(), [&](const surface::Other& o) { return o.name == name; });
        });
        entityBus_->add(unit->entity());
        surfaceBus_->add(unit);
        units_[start.name] = std::move(unit);
        look(); // so that the next one can follow it at once
        log_->info("{} is there ({})", start.name, model->name);
        return {true, start.name + " is there"};
    }

    Reply removeImpl(const std::string& name) override
    {
        if (const char* why = busy()) return {false, why};
        const auto it = units_.find(name);
        if (it == units_.end()) return {false, "there is no ship or vehicle called " + name};
        withdraw(it);
        return {true, name + " has left"};
    }

    Reply setTrafficImpl(const ShipTraffic& t) override
    {
        if (const char* why = busy()) return {false, why};
        if (t.ships == 0) {
            traffic_->set({}, 0, 0);
            setNextTraffic({});
            return {true, "no more ship traffic"};
        }
        if (!(std::abs(t.latitudeDeg) <= 80 && std::abs(t.longitudeDeg) <= 180)) return {false, "that is not a position on the map"};
        if (!(t.radiusKm >= 2 && t.radiusKm <= 200)) return {false, "the radius can be from 2 to 200 km"};
        if (t.ships > kMostTraffic) return {false, "there can be " + std::to_string(kMostTraffic) + " ships"};
        traffic_->set({t.latitudeDeg, t.longitudeDeg, 0}, t.radiusKm * 1000, static_cast<int>(t.ships));
        setNextTraffic(t);
        toldNowhere_ = false;
        return {true, std::to_string(t.ships) + " ships are coming"};
    }

    Reply setAisAreaImpl(const AisArea& area) override
    {
        if (!area.on) {
            listener_.reset();
            dropHeard([](const Heard&) { return true; });
            setNextAisArea({});
            setNextAisStatus({});
            return {true, "the AIS receiver is off"};
        }
        if (!(std::abs(area.latitudeDeg) <= 85 && std::abs(area.longitudeDeg) <= 180)) return {false, "that is not a position on the map"};
        if (!(area.radiusKm >= 1 && area.radiusKm <= 500)) return {false, "the radius can be from 1 to 500 km"};
        if (!listener_) {
            try {
                listener_ = std::make_unique<AisListener>(getAisFeed());
            } catch (const std::exception& e) {
                return {false, e.what()};
            }
        }
        setNextAisArea(area);
        return {true, "listening to the AIS receiver"};
    }

private:
    // A ship of which only the reports are known.
    struct Heard {
        surface::Track track;
        std::shared_ptr<AisShipImpl> ship;
        std::unique_ptr<SurfaceEntity> entity;
        const surface::Model* model = nullptr;
    };
    struct Shown { std::shared_ptr<AisShipImpl> ship; std::unique_ptr<SurfaceEntity> entity; };
    struct Due { double place = 0, papers = 0; };
    using Units = std::map<std::string, std::shared_ptr<SurfaceUnitImpl>>;

    static bool due(double& since, double passed, double period)
    {
        if ((since += passed) < period - 1e-6) return false;
        since = 0;
        return true;
    }

    std::uint16_t nextNumber() { return static_cast<std::uint16_t>(20000 + number_++ % 40000); } // after those of the aircraft

    void tellNews(const std::string& text)
    {
        log_->info("{}", text);
        news(text);
    }

    bool taken(const std::string& name) const
    {
        if (units_.count(name)) return true;
        for (const auto* c : contacts_->list.getObjects())
            if (c->asObject().getName() == name) return true;
        for (const auto* a : aircraft_->list.getObjects())
            if (a->getName() == name) return true;
        return false;
    }

    // Everybody who can be followed and has to be kept clear of.
    void look()
    {
        others_.clear();
        const auto add = [&](const surface::Unit& u) { others_.push_back({u.name(), u.motion().position, u.motion().velocity, u.motion().heading, u.model().vessel, !u.model().vessel}); };
        for (const auto& [name, unit] : units_) add(unit->unit());
        for (const surface::Civilian& c : traffic_->ships()) add(*c.ship);
        for (const auto& [mmsi, heard] : heard_)
            if (heard.ship) others_.push_back({heard.ship->getName(), heard.track.motion().position, heard.track.motion().velocity, heard.track.motion().heading, true, false});
        std::set<std::string> ours;
        for (const surface::Other& o : others_) ours.insert(o.name);
        for (const ContactInterface* c : contacts_->list.getObjects()) {
            const std::string name = c->asObject().getName();
            const ContactKind kind = c->getKind();
            const bool sea = kind == ContactKind::surfaceVessel || kind == ContactKind::submersibleVessel, land = kind == ContactKind::groundVehicle || kind == ContactKind::amphibiousVehicle;
            if ((!sea && !land) || ours.count(name)) continue;
            const ContactTrack& t = c->getTrack();
            const double heading = t.headingDeg * kDeg, speed = t.speedKt * kKnot;
            others_.push_back({name, {t.latitudeDeg, t.longitudeDeg, t.altitudeFt * flight::kFoot}, {speed * std::cos(heading), speed * std::sin(heading), 0}, heading, sea, land});
        }
    }

    void askGround(double seconds)
    {
        const auto& iris = requests_->list.getObjects();
        const double most = getTerrainQuestionsPerSecond();
        if (iris.empty() || most <= 0) {
            ground_.ask(0);
            return;
        }
        budget_ = std::min(budget_ + most * seconds, std::max(1.0, 0.1 * most));
        const auto questions = ground_.ask(static_cast<std::size_t>(budget_));
        budget_ -= static_cast<double>(questions.size());
        for (const surface::GroundQuestion& q : questions) {
            ig_interface::GeodeticHatHotRequest request;
            request.source.lat = q.at.lat;
            request.source.lon = q.at.lon;
            request.source.alt = q.at.alt;
            request.type = ig_interface::HatHotRequestType::extended;
            (*iris.begin())->requestHatHot(request, {this, [this, q](const sen::MethodResult<ig_interface::HatHotResponseBody>& answer) {
                const bool known = answer.isOk() && answer.getValue().valid && answer.getValue().hot;
                surface::Soil soil = known && answer.getValue().material ? soilOf(*answer.getValue().material) : surface::Soil::unknown;
                // Terrain made of pictures does not know its water. Out at sea it cannot be anything else.
                if (known && soil != surface::Soil::water && !coast_.land(q.at) && coast_.away(q.at, 1000) >= 1000) soil = surface::Soil::water;
                ground_.learn(q.id, known ? std::optional<double>(answer.getValue().hot->get()) : std::nullopt, soil);
            }});
        }
    }

    void readWeather(double passed)
    {
        if (!due(sinceWeather_, passed, 1) || fleets_->list.getObjects().empty()) return;
        const Weather& w = (*fleets_->list.getObjects().begin())->getWeather();
        const std::array<double, 3> key {w.windFromDeg, w.windKt, static_cast<double>(w.seaState)};
        if (weather_ == key) return;
        weather_ = key;
        sea_.set(w.seaState, toFlight(w).wind);
    }

    // While a recording plays, everything is off the buses, as the ships in it may well have the same names.
    void stepAside(double passed)
    {
        const auto& all = recordings_->list.getObjects();
        const bool playing = !all.empty() && (*all.begin())->getState() == RecordingState::playing;
        if (playing) back_ = kReturn;
        else if (away_) back_ -= passed;
        const bool away = playing || (away_ && back_ > 0);
        if (away == away_) return;
        away_ = away;
        const auto move = [&](const std::shared_ptr<sen::ObjectSource>& bus, const std::shared_ptr<sen::NativeObject>& object) { if (away) bus->remove(object); else bus->add(object); };
        for (const auto& [name, unit] : units_) move(entityBus_, unit->entity()), move(surfaceBus_, unit);
        for (const auto& [name, shown] : civilians_) move(entityBus_, shown.entity->object()), move(surfaceBus_, shown.ship);
        for (const auto& [mmsi, heard] : heard_)
            if (heard.ship) move(entityBus_, heard.entity->object()), move(surfaceBus_, heard.ship);
    }

    Units::iterator withdraw(Units::iterator it)
    {
        it->second->retire();
        entityBus_->remove(it->second->entity());
        surfaceBus_->remove(it->second);
        return units_.erase(it);
    }

    // ---- civilian ships ----

    void showCivilians()
    {
        std::set<std::string> here;
        for (surface::Civilian& c : traffic_->ships()) {
            const std::string& name = c.ship->name();
            here.insert(name);
            Shown& shown = civilians_[name];
            const bool fresh = !shown.ship;
            if (fresh) {
                shown.ship = std::make_shared<AisShipImpl>(name);
                shown.entity = makeEntity(name, c.ship->model().dis, true, c.papers.name.value_or(""), Team::neutral, nextNumber());
            }
            c.ship->takeNews();
            shown.entity->place(c.ship->motion());
            shown.entity->show(*c.ship);
            surface::AisReport papers = c.papers;
            papers.status = statusOf(*c.ship, c.papers.status.value_or(0));
            shown.ship->show(papers, c.ship->model().shape, false);
            if (fresh) entityBus_->add(shown.entity->object()), surfaceBus_->add(shown.ship);
        }
        for (auto it = civilians_.begin(); it != civilians_.end();) {
            if (here.count(it->first)) {
                ++it;
                continue;
            }
            entityBus_->remove(it->second.entity->object());
            surfaceBus_->remove(it->second.ship);
            it = civilians_.erase(it);
        }
        if (traffic_->nowhere() && !toldNowhere_) toldNowhere_ = true, tellNews("there is no room for ships there: is it at sea?");

        for (auto& [mmsi, heard] : heard_) {
            if (!heard.track.placed()) continue;
            const surface::AisReport& r = heard.track.known();
            const surface::Model* model = modelFor(r, heard.track.length());
            // One that says later what it is gets the right type.
            if (heard.ship && model != heard.model) removeHeard(heard);
            const bool fresh = !heard.ship;
            if (fresh) {
                const std::string name = "ais_" + std::to_string(mmsi);
                if (taken(name)) continue;
                heard.model = model;
                heard.ship = std::make_shared<AisShipImpl>(name);
                heard.entity = makeEntity(name, model->dis, true, r.name.value_or(""), Team::neutral, nextNumber());
            }
            heard.entity->place(heard.track.motion());
            heard.ship->show(r, model->shape, true);
            if (fresh) entityBus_->add(heard.entity->object()), surfaceBus_->add(heard.ship);
        }
    }

    static int statusOf(const surface::Unit& unit, int usual)
    {
        if (const auto* ship = dynamic_cast<const surface::Vessel*>(&unit); ship && (ship->anchored() || ship->aground())) return ship->aground() ? 6 : 1;
        const auto shafts = unit.shafts();
        return std::any_of(shafts.begin(), shafts.end(), [](const surface::Shaft& s) { return s.running; }) ? usual : 2;
    }

    // Tells about the simulated ships as often as AIS does.
    void talk(double passed)
    {
        for (auto& [mmsi, d] : dues_) d.place -= passed, d.papers -= passed;
        const auto tell = [&](const surface::Unit& unit, const surface::AisReport& papers) {
            const auto [it, fresh] = dues_.try_emplace(papers.mmsi);
            Due& d = it->second;
            const int status = statusOf(unit, papers.status.value_or(0));
            const surface::Motion& m = unit.motion();
            const double every = surface::reportEvery(std::hypot(m.velocity.x, m.velocity.y), std::abs(m.rates.z) > 0.25 * kDeg, status == 1, false);
            // Those who appear at once do not all speak at once.
            if (fresh) d.place = every * std::fmod(0.618 * papers.mmsi, 1.0), d.papers = d.place;
            d.place = std::min(d.place, every);
            if (d.place <= 0) radio_->tellPlace(papers, m, status), d.place += every;
            if (d.papers <= 0) radio_->tellPapers(papers), d.papers += kStaticEvery;
        };
        for (const auto& [name, unit] : units_)
            if (unit->papers()) tell(unit->unit(), *unit->papers());
        for (const surface::Civilian& c : traffic_->ships()) tell(*c.ship, c.papers);
        for (auto it = dues_.begin(); it != dues_.end();) it = it->second.place < -1 ? dues_.erase(it) : std::next(it);
    }

    // In the first step, not in registered(). There sen 0.7.2 holds a lock of the whole session of this object. Whoever opens another session meanwhile, such as
    // fleetManager, and the web server, which looks at both, can then wait for each other for good: with the files read there, one of ten starts of a busy computer.
    void open(sen::kernel::KernelApi& api)
    {
        shapes_ = surface::loadModels(getModelFolder());
        coast_.load(getCoastFile());
        traffic_.emplace(shapes_, static_cast<std::uint32_t>(std::chrono::steady_clock::now().time_since_epoch().count()));
        SurfaceModelList models;
        for (const surface::Model& m : shapes_) models.push_back(describe(m));
        setNextModels(models);

        surfaceBus_ = api.getSource(getSurfaceBus());
        entityBus_ = api.getSource(getEntityBus());
        radio_ = std::make_shared<AisRadio>("aisManager");
        aisBus_ = api.getSource(getAisBus()); // what is on a bus goes with the last one who holds it
        aisBus_->add(radio_);

        contacts_ = api.selectAllFrom<ContactInterface>(getContactBus());
        aircraft_ = api.selectAllFrom<sen::Object>(getAircraftBus()); // only for their names: those of a recording are of no type that is known here
        fleets_ = api.selectAllFrom<FleetManagerInterface>(getFleetBus());
        recordings_ = api.selectAllFrom<RecordingManagerInterface>(getRecordingBus());
        requests_ = api.selectAllFrom<ig_interface::RequestManagerInterface>(getTerrainBus());

        for (const SurfaceStart& start : getScenario())
            if (const Reply reply = spawnImpl(start); !reply.accepted) throw std::runtime_error(reply.message);
        if (getStartTraffic().ships > 0)
            if (const Reply reply = setTrafficImpl(getStartTraffic()); !reply.accepted) throw std::runtime_error("startTraffic: " + reply.message);
        if (getStartAisArea().on)
            if (const Reply reply = setAisAreaImpl(getStartAisArea()); !reply.accepted) throw std::runtime_error("startAisArea: " + reply.message);
    }

    // Why nothing can be ordered now, or nullptr.
    const char* busy() const { return !entityBus_ ? "it is only just starting" : away_ ? kAway : nullptr; }

    // ---- the receiver ----

    const surface::Model* modelFor(const surface::AisReport& r, double length) const
    {
        const int type = r.type.value_or(0);
        const char* id = type == 30 ? "fishing" : type == 36 || type == 37 ? "yacht" : type == 31 || type == 32 || type == 52 ? "tug" : type == 35 ? "frigate"
                         : (type >= 60 && type < 70) || (type >= 40 && type < 50) ? "ferry" : type >= 80 && type < 90 ? "tanker" : length > 200 ? "container" : length < 35 ? "fishing" : "cargo";
        const auto it = std::find_if(shapes_.begin(), shapes_.end(), [&](const surface::Model& m) { return m.id == id; });
        return it != shapes_.end() ? &*it : &shapes_.front();
    }

    void hear(double passed)
    {
        if (!listener_) return;
        const AisArea area = getNextAisArea();
        const GeoPoint centre {area.latitudeDeg, area.longitudeDeg, 0};
        for (const std::string& line : listener_->takeLines()) {
            const auto report = decoder_.read(line);
            if (!report) continue;
            ++messages_;
            const auto it = heard_.find(report->mmsi);
            if (report->position) {
                if (flight::distance(centre, *report->position) > area.radiusKm * 1000) continue;
                if (it == heard_.end() && heard_.size() >= kMostHeard) continue;
                heard_[report->mmsi].track.learn(*report);
            } else if (it != heard_.end()) it->second.track.learn(*report);
            else if (known_.size() < 20000) known_[report->mmsi].learn(*report); // who it is often comes before where it is
            if (const auto before = known_.find(report->mmsi); before != known_.end() && heard_.count(report->mmsi)) {
                surface::AisReport papers = before->second.known();
                papers.position.reset();
                heard_[report->mmsi].track.learn(papers);
                known_.erase(before);
            }
        }
        if (!due(sinceHeard_, passed, 1)) return;
        dropHeard([&](const Heard& h) {
            const int status = h.track.known().status.value_or(0);
            return h.track.age() > (status == 1 || status == 5 ? 900 : 600) || flight::distance(centre, h.track.motion().position) > area.radiusKm * 1100;
        });
        const auto shown = std::count_if(heard_.begin(), heard_.end(), [](const auto& h) { return h.second.ship != nullptr; });
        setNextAisStatus({listener_->connected(), listener_->problem(), messages_, static_cast<u32>(shown)});
        messages_ = 0;
    }

    void removeHeard(Heard& heard)
    {
        if (heard.ship && !away_) {
            entityBus_->remove(heard.entity->object());
            surfaceBus_->remove(heard.ship);
        }
        heard.ship.reset();
        heard.entity.reset();
    }

    template <typename Test>
    void dropHeard(Test gone)
    {
        for (auto it = heard_.begin(); it != heard_.end();) {
            if (!gone(it->second)) {
                ++it;
                continue;
            }
            removeHeard(it->second);
            it = heard_.erase(it);
        }
    }

    std::shared_ptr<spdlog::logger> log_;
    std::shared_ptr<sen::ObjectSource> surfaceBus_, entityBus_, aisBus_;
    std::shared_ptr<sen::Subscription<ContactInterface>> contacts_;
    std::shared_ptr<sen::Subscription<sen::Object>> aircraft_;
    std::shared_ptr<sen::Subscription<FleetManagerInterface>> fleets_;
    std::shared_ptr<sen::Subscription<RecordingManagerInterface>> recordings_;
    std::shared_ptr<sen::Subscription<ig_interface::RequestManagerInterface>> requests_;

    std::vector<surface::Model> shapes_;
    surface::Coast coast_;
    surface::Ground ground_;
    surface::Sea sea_;
    std::vector<surface::Other> others_;
    Units units_;
    std::optional<surface::Traffic> traffic_;
    std::map<std::string, Shown> civilians_;
    std::map<std::uint32_t, Due> dues_;
    std::shared_ptr<AisRadio> radio_;

    std::unique_ptr<AisListener> listener_;
    surface::AisDecoder decoder_;
    std::map<std::uint32_t, Heard> heard_;
    std::map<std::uint32_t, surface::Track> known_; // who they are, of those who have not said where they are

    std::optional<sen::TimeStamp> time_;
    std::array<double, 3> weather_ {-1, -1, -1};
    double sinceTrack_ = 0, sinceGauges_ = 0, sinceTraffic_ = 0, sinceShown_ = 0, sinceWeather_ = 1, sinceHeard_ = 0, budget_ = 0, back_ = 0;
    std::uint32_t number_ = 0;
    u32 messages_ = 0;
    bool away_ = false, toldNowhere_ = false;
};

SEN_EXPORT_CLASS(SurfaceManagerImpl)

} // namespace talos
