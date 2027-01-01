#include "airports.h"
#include "carrier.h"
#include "contacts.h"
#include "convert.h"
#include "effects.h"
#include "environment.h"
#include "iris_ground.h"
#include "recordings.h"
#include "smart_aircraft.h"

#include "stl/talos/talos.stl.h"

#include "sen/kernel/component_api.h"

#include <algorithm>
#include <cmath>
#include <map>
#include <optional>
#include <set>
#include <spdlog/logger.h>
#include <stdexcept>

namespace talos {

namespace {

// After a stall longer than this the simulation goes on from where it was, rather than rushing to catch up.
constexpr double kLongestStep = 0.5; // s

constexpr double kInstrumentPeriod = 0.05; // s

// How often Iris is asked again about a runway that somebody uses: the ground there gets finer when its cameras come closer.
constexpr double kRunwayPeriod = 3;      // s
constexpr double kRunwayRange = 40000;   // m

constexpr const char* kAway = "a recording is playing, and the fleet waits until it is over";

} // namespace

// Runs all aircraft in step with the clock of sen and puts them on their buses.
class FleetManagerImpl final : public FleetManagerBase {
    SEN_NOCOPY_NOMOVE(FleetManagerImpl)

public:
    using FleetManagerBase::FleetManagerBase;
    ~FleetManagerImpl() override = default;

    void registered(sen::kernel::RegistrationApi& api) override
    {
        log_ = api.getOrCreateLogger("talos");
        // These are twins with the same name, and names are unique on a bus.
        if (getAircraftBus() == getEntityBus()) throw std::runtime_error("aircraftBus and entityBus have to be different buses");
        if (getContactBus() == getPlatformBus()) throw std::runtime_error("contactBus and platformBus have to be different buses");
        fleet_.emplace(getModelFolder(), getJsbsimFolder());
        aircraftBus_ = api.getSource(getAircraftBus());
        entityBus_ = api.getSource(getEntityBus());
        effectBus_ = api.getSource(getEffectBus());
        detonationBus_ = api.getSource(getDetonationBus());
        detonations_ = std::make_shared<Detonations>("detonationManager");
        detonationBus_->add(detonations_);

        const double most = getTerrainQuestionsPerSecond();
        if (!(most >= 0 && most <= 1000)) throw std::runtime_error("terrainQuestionsPerSecond has to be between 0 and 1000");
        ground_.emplace(api, *this, fleet_->terrain(), getTerrainBus(), most);

        decks_.emplace(api, *this, getTerrainBus());
        airports_.emplace(api, *this, getTerrainBus(), getRunwayFile());
        contacts_.emplace(api, getPlatformBus(), getContactBus());

        environment_.emplace(api.getSource(getEnvironmentBus()), getStartTime());
        if (const Reply reply = setWeatherImpl(getStartWeather()); !reply.accepted) throw std::runtime_error("startWeather: " + reply.message);
        setNextDayTime(environment_->time());

        const auto recordingBus = api.getSource(getRecordingBus());
        recordings_ = std::make_shared<Recordings>("recordingManager", api, recordingBus, getRecordedBuses(), getRecordingFolder(), getControlBus(),
                                                   [this](bool show) { showFleet(show); });
        recordingBus->add(recordings_);

        ModelList models;
        for (const flight::Model& m : fleet_->models()) models.push_back(describe(m));
        setNextModels(models);

        for (const Start& start : getScenario())
            if (const Reply reply = spawnImpl(start); !reply.accepted) throw std::runtime_error(reply.message);
    }

    void update(sen::kernel::RunApi& api) override
    {
        const sen::TimeStamp now = api.getTime();
        const double passed = time_ ? (now - *time_).toSeconds() : 0;
        time_ = now;
        if (passed > kLongestStep) log_->warn("the simulation lost {:.1f} s: this computer is too slow or was asleep", passed);
        sinceInstruments_ += passed;
        const bool instruments = sinceInstruments_ >= kInstrumentPeriod - 1e-6;
        if (instruments) sinceInstruments_ = 0;

        contacts_->update(api, now, instruments);
        recordings_->advance(now);
        if (environment_->advance(passed)) setNextDayTime(environment_->time());
        if (away_) return;
        ground_->update(std::clamp(passed, 0.0, kLongestStep));
        airports_->update(passed);
        if ((sinceRunways_ += passed) >= kRunwayPeriod) {
            sinceRunways_ = 0;
            measureRunways();
        }
        if ((sinceTerrain_ += passed) >= 1) {
            sinceTerrain_ = 0;
            setNextTerrain({ground_->connected(), static_cast<u32>(fleet_->terrain().known()), ground_->takeCount()});
        }
        for (const auto& [name, ship] : fleet_->carriers()) decks_->update(ship, std::clamp(passed, 0.0, kLongestStep), fleet_->wheelsNear(*ship));
        fleet_->setVisitors(contacts_->visitors());
        fleet_->advance(std::clamp(passed, 0.0, kLongestStep));
        for (const flight::Shot& first : fleet_->takeLaunches())
            if (const auto it = aircraft_.find(first.from); it != aircraft_.end()) it->second->entity()->tellFire(first);
        for (const flight::Crash& crash : fleet_->takeCrashes()) showCrash(crash);
        for (const flight::Impact& impact : fleet_->takeImpacts()) showImpact(impact);
        for (const std::string& name : fleet_->takeLandings())
            if (const auto it = aircraft_.find(name); it != aircraft_.end()) log_->info("{} has landed", name), withdraw(it);
        bringGliders();

        // JSBSim runs in fixed steps, so what it shows can be a moment behind the clock.
        const double late = fleet_->pending();
        for (auto& [name, aircraft] : aircraft_) aircraft->show(late, instruments);
        for (auto& [name, ship] : carriers_) ship->show(late);
        showAll(flares_, fleet_->flares(), late, [](const flight::Flare& f) { return std::make_shared<FlareEntity>(f.id); });
        showAll(shots_, fleet_->shots(), late, [](const flight::Shot& s) { return std::make_shared<ShotEntity>(s); });
    }

protected:
    Reply spawnImpl(const Start& start) override
    {
        if (const Reply reply = canCome(start.name); !reply.accepted) return reply;
        const flight::Model* model = fleet_->findModel(start.model);
        if (!model) return {false, "there is no aircraft model '" + start.model + "'"};
        for (const double n : {start.latitudeDeg, start.longitudeDeg, start.altitudeFt, start.headingDeg, start.speedKt})
            if (!std::isfinite(n)) return {false, "that is not a number"};
        return put(start.name, *model, start.team, [&]() -> flight::Aircraft& { return fleet_->spawn(start.name, model->id, toFlight(start, *model)); });
    }

    Reply spawnAtAirportImpl(const AirportStart& start) override
    {
        if (const Reply reply = canCome(start.name); !reply.accepted) return reply;
        if (!fleet_->findModel(start.model)) return {false, "there is no aircraft model '" + start.model + "'"};
        if (start.airport.empty()) return {false, "at which airport?"};
        if (fleet_->findCarrier(start.airport)) return comeToShip(start);
        const flight::Airport* known = airports_->book().search(start.airport, {}, 0);
        // Without Iris the answer is there at once.
        coming_.insert(start.name);
        const auto reply = std::make_shared<std::optional<Reply>>();
        const auto waits = std::make_shared<bool>(false);
        airports_->ask(known ? known->code : start.airport, [this, start, reply, waits](const flight::Airport* airport) {
            coming_.erase(start.name);
            *reply = comeTo(start, airport);
            if (*waits && !(*reply)->accepted) news(start.name + " cannot come: " + (*reply)->message);
        });
        if (*reply) return **reply;
        *waits = true;
        return {true, start.name + " comes to " + (known ? known->code : start.airport) + " as soon as Iris has told where the runway is"};
    }

    AirportInfoList findAirportsImpl(f64 latitudeDeg, f64 longitudeDeg, f64 rangeKm, f64 runwayM) override
    {
        AirportInfoList list;
        if (!(std::abs(latitudeDeg) <= 90 && std::abs(longitudeDeg) <= 180 && rangeKm > 0) || !std::isfinite(runwayM)) return list;
        const flight::GeoPoint from{latitudeDeg, longitudeDeg, 0};
        for (const flight::Airport* a : airports_->book().near(from, rangeKm * 1000, runwayM, 20)) list.push_back(describe(*a, from));
        return list;
    }

    Reply removeImpl(const std::string& name) override
    {
        if (away_) return {false, kAway};
        if (const auto ship = carriers_.find(name); ship != carriers_.end()) {
            if (!fleet_->sink(name)) return {false, "somebody is on its deck or about to land there"};
            entityBus_->remove(ship->second);
            carriers_.erase(ship);
            return {true, name + " has left"};
        }
        const auto it = aircraft_.find(name);
        if (it == aircraft_.end()) return {false, "there is no aircraft called " + name};
        withdraw(it);
        fleet_->remove(name);
        return {true, name + " has left"};
    }

    Reply sailCarrierImpl(const std::string& name, f64 latitudeDeg, f64 longitudeDeg, f64 headingDeg, f64 speedKt) override
    {
        if (away_) return {false, kAway};
        if (!std::isfinite(latitudeDeg + longitudeDeg + headingDeg + speedKt)) return {false, "that is not a number"};
        const bool fresh = !fleet_->findCarrier(name);
        if (fresh)
            if (const Reply reply = canCome(name); !reply.accepted) return reply;
        const Reply reply = toReply(fleet_->sail(name, {latitudeDeg, longitudeDeg, 0}, headingDeg * flight::kDeg, speedKt * flight::kKnot));
        if (!reply.accepted || !fresh) return reply;
        const auto ship = std::make_shared<CarrierEntity>(fleet_->findCarrier(name), ++number_);
        entityBus_->add(ship);
        carriers_[name] = ship;
        log_->info("{} is at sea", name);
        return reply;
    }

    Reply moveElevatorImpl(const std::string& carrier, u32 number, bool down) override
    {
        const auto ship = fleet_->findCarrier(carrier);
        if (!ship) return {false, "there is no carrier called " + carrier};
        if (number < 1 || number > 2) return {false, "the elevators are 1 and 2"};
        ship->moveElevator(static_cast<int>(number), down);
        return {true, down ? "going down" : "coming up"};
    }

    Reply setWeatherImpl(const Weather& weather) override
    {
        if (const std::string wrong = whatIsWrong(weather); !wrong.empty()) return {false, wrong};
        fleet_->setWeather(toFlight(weather));
        environment_->show(weather);
        setNextWeather(weather);
        return {true, "the weather has changed"};
    }

    Reply setTimeImpl(const DayTime& time) override
    {
        if (!(time.unixSeconds >= kEarliest && time.unixSeconds <= kLatest)) return {false, "the date can be from 1950 to 2100"};
        environment_->setTime(time);
        setNextDayTime(time);
        return {true, "the time has changed"};
    }

    Reply detonateImpl(f64 latitudeDeg, f64 longitudeDeg, f64 altitudeFt, const BlastSize& size) override
    {
        if (away_) return {false, kAway};
        if (!(std::abs(latitudeDeg) <= 90 && std::abs(longitudeDeg) <= 180)) return {false, "that is not a position on the map"};
        if (!(altitudeFt >= -2000 && altitudeFt <= 100000)) return {false, "an explosion can be between -2000 and 100000 ft"};
        detonations_->tell({latitudeDeg, longitudeDeg, altitudeFt * flight::kFoot}, size);
        detonated(latitudeDeg, longitudeDeg, altitudeFt, size, "an explosion");
        return {true, "exploded"};
    }

private:
    using Flying = std::map<std::string, std::shared_ptr<SmartAircraftImpl>>;

    // Whether there can be another aircraft, with this name.
    Reply canCome(const std::string& name) const
    {
        if (away_) return {false, kAway};
        if (carriers_.count(name)) return {false, "there already is a carrier called " + name};
        if (aircraft_.count(name) || coming_.count(name)) return {false, "there already is an aircraft called " + name};
        if (contacts_->has(name)) return {false, "another program already has something called " + name};
        return {true, {}};
    }

    // Puts an aircraft on a catapult or the deck of a carrier, or in the air behind it.
    Reply comeToShip(const AirportStart& start)
    {
        int catapult = 0;
        if (!start.onFinal && start.runway != "deck") {
            const std::string digits = start.runway.empty() ? "1" : start.runway.substr(start.runway.size() - 1);
            if (digits[0] < '1' || digits[0] > '4') return {false, "a carrier has the catapults 1 to 4, and the deck"};
            catapult = digits[0] - '0';
        }
        const flight::Model& model = *fleet_->findModel(start.model);
        const Reply reply = put(start.name, model, start.team, [&]() -> flight::Aircraft& {
            return start.onFinal ? fleet_->spawnBehind(start.airport, start.name, model.id) : fleet_->spawnOn(start.airport, start.name, model.id, catapult);
        });
        if (!reply.accepted) return reply;
        return {true, start.name + (start.onFinal ? " is about to land on " : catapult ? " stands on catapult " + std::to_string(catapult) + " of " : " stands on the deck of ") + start.airport};
    }

    // Puts an aircraft on a runway of this airport, or in the air before it.
    Reply comeTo(const AirportStart& start, const flight::Airport* airport)
    {
        if (const Reply reply = canCome(start.name); !reply.accepted) return reply;
        if (!airport) return {false, "there is no airport " + start.airport};
        const flight::Model& model = *fleet_->findModel(start.model);
        const flight::Runway* chosen = flight::choose(*airport, start.runway, fleet_->weather().wind, 1.2 * (start.onFinal ? model.landingRun : model.takeOffRun));
        if (!chosen) return {false, airport->code + " has no runway " + start.runway};
        const flight::Runway runway = *chosen;
        const Reply reply = put(start.name, model, start.team, [&]() -> flight::Aircraft& {
            if (!start.onFinal) return standOn(runway, start.name, model);
            const flight::Start before = flight::onFinal(model, runway);
            for (const auto& [name, other] : fleet_->aircraft())
                if (flight::distance(other->state().position, before.position) < 1500) throw std::runtime_error(name + " is there already");
            flight::Aircraft& flying = fleet_->spawn(start.name, model.id, before);
            if (const flight::Reply can = flying.pilot().land(runway); !can.accepted) throw std::runtime_error(can.message);
            return flying;
        });
        if (!reply.accepted) return reply;
        return {true, start.name + (start.onFinal ? " is about to land on runway " : " stands on runway ") + runway.label()};
    }

    // At the beginning of the runway, or in front of who stands there already.
    flight::Aircraft& standOn(const flight::Runway& runway, const std::string& name, const flight::Model& model)
    {
        constexpr int kPlaces = 6;
        for (int place = 0;; ++place) {
            const double along = 100 * place;
            const flight::GeoPoint at = runway.at(along);
            const bool taken = std::any_of(fleet_->aircraft().begin(), fleet_->aircraft().end(), [&](const auto& other) {
                return other.second->pilot().onGround() && flight::distance(other.second->state().position, at) < 90;
            });
            if (!taken || place == kPlaces) return fleet_->spawnOn(runway, name, model.id, along);
        }
    }

    // Sends an aircraft to a runway.
    Reply land(const std::string& name, const std::string& code, const std::string& runway, bool touchAndGo)
    {
        if (const auto ship = fleet_->findCarrier(code)) return aircraft_.at(name)->tell({}, [ship](flight::Pilot& p) { return p.landOn(ship); });
        const auto go = [this, name, code, runway, touchAndGo](const flight::Airport* airport) -> Reply {
            const auto it = aircraft_.find(name);
            if (it == aircraft_.end()) return {false, name + " has left"};
            if (!airport) return {false, "there is no airport " + code};
            const flight::Aircraft& flying = *fleet_->aircraft().at(name);
            const flight::Runway* chosen = flight::choose(*airport, runway, flying.state().wind, 1.2 * flying.model().landingRun);
            if (!chosen) return {false, airport->code + " has no runway " + runway};
            return it->second->tell({}, [to = *chosen, touchAndGo](flight::Pilot& p) { return p.land(to, touchAndGo); });
        };
        // The pilot goes there at once. What Iris says about the heights comes in time for the landing.
        sinceRunways_ = kRunwayPeriod;
        const flight::Aircraft& flying = *fleet_->aircraft().at(name);
        const flight::Airport* known = airports_->book().search(code, flying.state().position, 1.2 * flying.model().landingRun);
        if (!known && code.empty()) return {false, "there is no airport with a runway that is long enough"};
        if (known && flight::choose(*known, runway, {}, 0)) return go(known);
        const auto reply = std::make_shared<std::optional<Reply>>();
        const auto waits = std::make_shared<bool>(false);
        airports_->ask(code, [this, go, name, reply, waits](const flight::Airport* airport) {
            *reply = go(airport);
            if (const auto it = aircraft_.find(name); *waits && it != aircraft_.end()) it->second->news((*reply)->message);
        });
        if (*reply) return **reply;
        *waits = true;
        return {true, "asking Iris about " + code};
    }

    // Has Iris tell the heights of the runways that somebody uses now.
    void measureRunways()
    {
        if (!airports_->connected()) return;
        std::set<std::string> codes;
        for (const auto& [name, a] : fleet_->aircraft())
            if (const flight::Runway* r = a->pilot().runway(); r && flight::distance(a->state().position, r->start) < kRunwayRange) codes.insert(r->airport);
        for (const std::string& code : codes)
            airports_->ask(code, [this](const flight::Airport* airport) {
                if (!airport) return;
                for (const auto& [name, a] : fleet_->aircraft()) {
                    const flight::Runway* used = a->pilot().runway();
                    if (!used || used->airport != airport->code) continue;
                    for (const flight::Runway& r : airport->runways)
                        // Not the published heights again once the real ones are known.
                        if (r.name == used->name && !r.profile.empty() && flight::distance(r.start, used->start) < 300) {
                            a->pilot().correct(r);
                            break;
                        }
                }
            });
    }

    // Takes everything that flies off the buses, where it waits, or puts it back.
    void showFleet(bool show)
    {
        away_ = !show;
        for (const auto& [name, aircraft] : aircraft_) {
            if (show) {
                entityBus_->add(aircraft->entity());
                aircraftBus_->add(aircraft);
            } else {
                entityBus_->remove(aircraft->entity());
                aircraftBus_->remove(aircraft);
            }
        }
        for (const auto& [name, ship] : carriers_) {
            if (show) entityBus_->add(ship);
            else entityBus_->remove(ship);
        }
        if (show) {
            detonationBus_->add(detonations_);
            return;
        }
        detonationBus_->remove(detonations_);
        // These come back by themselves with the next step.
        for (const auto& [id, flare] : flares_) effectBus_->remove(flare);
        for (const auto& [id, shot] : shots_) effectBus_->remove(shot);
        flares_.clear();
        shots_.clear();
    }

    // `make` makes it in the fleet, or throws why it cannot.
    Reply put(const std::string& name, const flight::Model& model, Team team, const std::function<flight::Aircraft&()>& make)
    {
        try {
            flight::Aircraft& flying = make();
            auto aircraft = std::make_shared<SmartAircraftImpl>(
                flying, team, ++number_,
                [this](const std::string& other) { return aircraft_.count(other) > 0 || contacts_->has(other); },
                Ropes{[this](const std::string& tug) { return towGlider(tug); }, [this](const std::string& end) { return release(end); },
                      [this](const std::string& tug) { return fleet_->towedBy(tug); }},
                [this](const std::string& who, const std::string& airport, const std::string& runway, bool again) { return land(who, airport, runway, again); });
            entityBus_->add(aircraft->entity());
            aircraftBus_->add(aircraft);
            aircraft_[name] = std::move(aircraft);
        } catch (const std::exception& e) {
            fleet_->remove(name);
            return {false, e.what()};
        }
        log_->info("{} is flying ({})", name, model.name);
        return {true, name + " is flying"};
    }

    Reply towGlider(const std::string& tug)
    {
        const auto& models = fleet_->models();
        const auto glider = std::find_if(models.begin(), models.end(), [](const flight::Model& m) { return m.glider; });
        if (glider == models.end()) return {false, "there is no model of a glider"};
        std::string why;
        fleet_->behindTug(tug, *glider, why);
        if (!why.empty()) return {false, why};
        waiting_[tug] = &*glider;
        return {true, "slowing down; the glider comes once it flies straight and level"};
    }

    Reply release(const std::string& name)
    {
        const bool waited = waiting_.erase(name) > 0;
        const Reply reply = toReply(fleet_->release(name));
        return waited ? Reply{true, "no glider then"} : reply;
    }

    // Puts a glider behind each aircraft that waits for one and flies well for it now.
    void bringGliders()
    {
        for (auto it = waiting_.begin(); it != waiting_.end();) {
            const auto& [tug, glider] = *it;
            std::string why;
            const auto start = fleet_->behindTug(tug, *glider, why);
            if (!start && why.empty()) {
                ++it;
                continue;
            }
            if (start) {
                std::string name = tug + "_glider";
                for (int i = 2; aircraft_.count(name) || contacts_->has(name); ++i) name = tug + "_glider" + std::to_string(i);
                if (put(name, *glider, aircraft_.at(tug)->getTeam(), [&, glider = glider]() -> flight::Aircraft& { return fleet_->spawn(name, glider->id, *start); }).accepted) fleet_->startTow(tug, name);
                else fleet_->release(tug, "no glider can come here");
            }
            it = waiting_.erase(it);
        }
    }

    // Takes an aircraft off both buses.
    void withdraw(Flying::iterator it)
    {
        it->second->retire();
        entityBus_->remove(it->second->entity());
        aircraftBus_->remove(it->second);
        aircraft_.erase(it);
    }

    void showCrash(const flight::Crash& crash)
    {
        for (const std::string& name : crash.aircraft)
            if (const auto it = aircraft_.find(name); it != aircraft_.end()) withdraw(it);
        detonations_->tell(crash);
        const std::string text = crash.aircraft.size() == 1 ? crash.aircraft.front() + " hit the ground"
                                                            : crash.aircraft.front() + " and " + crash.aircraft.back() + " collided";
        log_->info("{}", text);
        detonated(crash.position.lat, crash.position.lon, crash.position.alt / flight::kFoot, BlastSize::large, text);
    }

    void showImpact(const flight::Impact& impact)
    {
        const flight::Shot& shot = impact.shot;
        const bool missile = shot.kind == flight::Shot::Kind::missile;
        detonations_->tell(impact);
        const std::string text = !missile             ? std::string()
                                 : impact.hit.empty() ? "a missile from " + shot.from + " reached nobody"
                                                      : "a missile from " + shot.from + " reached " + impact.hit;
        detonated(shot.position.lat, shot.position.lon, shot.position.alt / flight::kFoot,
                  missile ? BlastSize::medium : BlastSize::small, text);
    }

    template <typename T>
    using Shown = std::map<std::uint32_t, std::shared_ptr<T>>;

    // Puts exactly these flares, or shots, on the effect bus. `make` makes the entity of a new one.
    template <typename T, typename State, typename Make>
    void showAll(Shown<T>& shown, const std::vector<State>& states, double late, const Make& make)
    {
        Shown<T> now;
        for (const State& state : states) {
            const auto it = shown.find(state.id);
            const bool fresh = it == shown.end();
            const std::shared_ptr<T> entity = fresh ? make(state) : it->second;
            entity->show(state, late);
            if (fresh) effectBus_->add(entity);
            else shown.erase(it);
            now[state.id] = entity;
        }
        for (const auto& [id, gone] : shown) effectBus_->remove(gone);
        shown = std::move(now);
    }

    std::shared_ptr<spdlog::logger> log_;
    std::optional<flight::Fleet> fleet_;
    std::optional<IrisGround> ground_;
    std::optional<Airports> airports_;
    std::optional<DeckMeasure> decks_;
    std::optional<Contacts> contacts_;
    std::optional<Environment> environment_;
    std::shared_ptr<sen::ObjectSource> aircraftBus_, entityBus_, effectBus_, detonationBus_;
    std::shared_ptr<Detonations> detonations_;
    std::shared_ptr<Recordings> recordings_;
    std::map<std::string, std::shared_ptr<CarrierEntity>> carriers_;
    bool away_ = false; // off the buses, because a recording plays
    Flying aircraft_;
    std::set<std::string> coming_; // to an airport, as soon as Iris has answered
    Shown<FlareEntity> flares_;
    Shown<ShotEntity> shots_;
    std::optional<sen::TimeStamp> time_;
    std::map<std::string, const flight::Model*> waiting_; // for a glider, by the name of who will tow it
    double sinceInstruments_ = 0, sinceTerrain_ = 0, sinceRunways_ = 0;
    std::uint16_t number_ = 0;
};

SEN_EXPORT_CLASS(FleetManagerImpl)

} // namespace talos
