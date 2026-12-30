#pragma once

#include "entity.h"
#include "transponder.h"

#include "stl/talos/talos.stl.h"

#include "flight/fleet.h"

#include <functional>
#include <memory>

namespace talos {

// What an aircraft asks of the fleet about the rope to a glider.
struct Ropes {
    std::function<Reply(const std::string&)> take, release;
    std::function<std::string(const std::string&)> towedBy;
};

// Sends an aircraft to a runway: its name, the airport, the runway, and whether to take off again at once.
using Land = std::function<Reply(const std::string&, const std::string&, const std::string&, bool)>;

// Takes the orders for one aircraft and shows what it does. It lives only as long as it is on the bus, but somebody may
// still hold it after that, so the aircraft itself can go away first.
class SmartAircraftImpl final : public SmartAircraftBase {
    SEN_NOCOPY_NOMOVE(SmartAircraftImpl)

public:
    // `isFlying` tells whether an aircraft or a contact with that name exists.
    SmartAircraftImpl(flight::Aircraft& aircraft, Team team, std::uint16_t number,
                      std::function<bool(const std::string&)> isFlying, Ropes ropes, Land land, const SecretCodes& codes);
    ~SmartAircraftImpl() override = default;

    const std::shared_ptr<Entity>& entity() const { return entity_; }
    const std::shared_ptr<TransponderEntity>& transponder() const { return transponder_; }

    // The number of its rpr.Aircraft.
    std::uint16_t number() const { return number_; }

    // Publishes the state of the aircraft, which is `late` seconds old. The instruments are only read when asked, since people do not
    // need them as often.
    void show(double late, bool instruments);

    // The aircraft is gone.
    void retire() { aircraft_ = nullptr; }

    // Hands a command to the pilot, unless one of the numbers in it is not a number.
    Reply tell(std::initializer_list<double> numbers, const std::function<flight::Reply(flight::Pilot&)>& command);

protected:
    Reply flyHeadingImpl(f64 headingDeg, const Side& side) override;
    Reply setAltitudeImpl(f64 altitudeFt) override;
    Reply setSpeedImpl(f64 speedKt) override;
    Reply flyRouteImpl(const Route& route, bool repeat) override;
    Reply orbitImpl(f64 latitudeDeg, f64 longitudeDeg, f64 radiusKm, bool clockwise) override;
    Reply joinFormationImpl(const std::string& leader, f64 rightM, f64 behindM, f64 aboveM) override;
    Reply hardTurnImpl(f64 headingDeg, const Side& side, f64 loadG) override;
    Reply flyFigureImpl(const Figure& figure, const Side& side) override;
    Reply flyFiguresImpl(const FigureList& figures, const Side& side) override;
    Reply flyExerciseImpl(const Exercise& exercise) override;
    Reply holdOverImpl(f64 latitudeDeg, f64 longitudeDeg, f64 inboundDeg, f64 legKm, const Side& side) override;
    Reply climbBestImpl(f64 altitudeFt) override;
    Reply arriveAtImpl(f64 latitudeDeg, f64 longitudeDeg, f64 seconds) override;
    Reply searchAreaImpl(const SearchPattern& pattern, f64 latitudeDeg, f64 longitudeDeg, f64 headingDeg, f64 sizeKm, f64 spacingKm) override;
    Reply flyLineImpl(const Route& points) override;
    Reply takeStickImpl(f64 roll, f64 pull, f64 rudder, f64 throttle, bool brakes) override;
    Reply useTacticImpl(const Tactic& tactic, const std::string& rival) override;
    Reply flyTogetherImpl(const TeamOrder& order) override;
    Reply setSmokeImpl(const Smoke& smoke) override;
    Reply towGliderImpl() override;
    Reply releaseRopeImpl() override;
    Reply chaseImpl(const std::string& target, f64 distanceM) override;
    Reply evadeImpl(const NameList& rivals) override;
    Reply mockFightImpl(const NameList& rivals) override;
    Reply dropFlaresImpl(u32 count) override;
    Reply fireMissileImpl(const std::string& target) override;
    Reply fireBulletsImpl(u32 count) override;
    Reply failImpl(const Failure& failure, u32 engine) override;
    Reply repairImpl() override;
    Reply takeOffImpl(f64 altitudeFt) override;
    Reply landImpl(const std::string& airport, const std::string& runway, bool touchAndGo) override;
    Reply levelOffImpl() override;
    Reply setTransponderImpl(const TransponderMode& mode) override;
    Reply squawkImpl(u32 code) override;
    Reply identImpl() override;

private:
    Instruments seen() const;
    Mission busyWith() const;

    // Why these cannot be the rivals of this aircraft, or nothing if they can.
    std::string wrongWith(const NameList& rivals) const;

    flight::Aircraft* aircraft_;
    std::function<bool(const std::string&)> isFlying_;
    Ropes ropes_;
    Land land_;
    std::shared_ptr<Entity> entity_;
    std::shared_ptr<TransponderEntity> transponder_;
    std::uint16_t number_;
    Smoke smoke_ = Smoke::white; // the colour, whether it is on or not
};

} // namespace talos
