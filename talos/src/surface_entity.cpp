#include "surface_entity.h"

#include "convert.h"

#include "surface/vehicle.h"
#include "surface/vessel.h"

#include "rpr/rpr-physical_v2.0.xml.h"

#include <cmath>

namespace talos {

namespace {

constexpr double kPartStep = 0.002; // rad; parts that move less are not worth a message

rpr::EntityTypeStruct typeOf(const std::array<int, 7>& dis)
{
    rpr::EntityTypeStruct t;
    t.entityKind = static_cast<u8>(dis[0]);
    t.domain = static_cast<u8>(dis[1]);
    t.countryCode = static_cast<u16>(dis[2]);
    t.category = static_cast<u8>(dis[3]);
    t.subcategory = static_cast<u8>(dis[4]);
    t.specific = static_cast<u8>(dis[5]);
    t.extra = static_cast<u8>(dis[6]);
    return t;
}

template <typename Base>
class Platform final : public Base {
    SEN_NOCOPY_NOMOVE(Platform)

public:
    using Base::Base;
    ~Platform() override = default;
};

template <typename Base>
class Shown final : public SurfaceEntity {
public:
    Shown(const std::string& name, const rpr::EntityTypeStruct& type, const std::string& marking, Team team, std::uint16_t number)
        : platform_(std::make_shared<Platform<Base>>(name, type, identifier(number), type)), object_(platform_)
    {
        rpr::MarkingStruct text;
        text.markingEncodingType = rpr::MarkingEncodingEnum8::ascii;
        for (std::size_t i = 0; i < 11; ++i) text.markingData.push_back(i < marking.size() ? static_cast<u8>(marking[i]) : u8 {0});
        platform_->setNextMarking(text);
        platform_->setNextForceIdentifier(team == Team::blue ? rpr::ForceIdentifierEnum8::friendly : team == Team::red ? rpr::ForceIdentifierEnum8::opposing : rpr::ForceIdentifierEnum8::neutral);
    }

    const std::shared_ptr<sen::NativeObject>& object() const override { return object_; }

    void place(const surface::Motion& m) override
    {
        platform_->setNextSpatial(spatialOf({m.position, m.velocity, m.acceleration, m.heading, m.pitch, m.roll, m.rates}, 0));
    }

    void show(const surface::Unit& unit) override
    {
        showEngines(unit);
        showParts(unit);
        showLights(unit);
        showDamage(unit);
        if (unit.model().hatch) platform_->setNextHatchState(unit.hatchOpen() ? rpr::HatchStateEnum32::primaryHatchIsOpen : rpr::HatchStateEnum32::primaryHatchIsClosed);
        // A vehicle raises dust, more on soft ground and at speed. The wake of a ship is made from its speed by whoever draws it.
        auto dust = rpr::TrailingEffectsCodeEnum32::noTrail;
        if (const auto* car = dynamic_cast<const surface::Vehicle*>(&unit)) {
            const double fast = std::abs(car->speed()) * (car->soil() == surface::Soil::soft ? 1.5 : car->soil() == surface::Soil::firm ? 1 : 0) * (unit.model().car.mass > 1e4 ? 1.4 : 1);
            dust = fast > 14 ? rpr::TrailingEffectsCodeEnum32::largeTrail : fast > 7 ? rpr::TrailingEffectsCodeEnum32::mediumTrail : fast > 2.5 ? rpr::TrailingEffectsCodeEnum32::smallTrail : dust;
        }
        platform_->setNextTrailingEffectsCode(dust);
    }

private:
    void showEngines(const surface::Unit& unit)
    {
        rpr::PropulsionSystemDataStructLengthlessArray engines;
        bool running = false;
        for (const surface::Shaft& s : unit.shafts()) {
            rpr::PropulsionSystemDataStruct data;
            // In steps, so that this is not sent all the time.
            data.powerSetting = static_cast<f32>(std::round(100 * s.power));
            data.engineRPM = static_cast<f32>(unit.model().vessel ? std::round(s.rpm) : 25 * std::round(s.rpm / 25));
            engines.push_back(data);
            running = running || s.running;
        }
        platform_->setNextPropulsionSystemsData(engines);
        platform_->setNextPowerPlantOn(running);
        platform_->setNextEngineSmokeOn(!unit.model().vessel && !unit.model().car.engine.turbine && !unit.shafts().empty() && unit.shafts().front().power > 0.9);
    }

    void showParts(const surface::Unit& unit)
    {
        using Part = rpr::ArticulatedPartsTypeEnum32;
        using Metric = rpr::ArticulatedTypeMetricEnum32;
        struct Value { Part part; Metric metric; double value; int to; };
        std::vector<Value> values;
        if (unit.model().turret) {
            values.push_back({Part::primaryTurretNumber1, Metric::azimuth, unit.turret(), 0});
            values.push_back({Part::primaryGunNumber1, Metric::elevation, unit.gun(), 1}); // sits on the turret
        }
        if (const auto* ship = dynamic_cast<const surface::Vessel*>(&unit)) {
            values.push_back({Part::rudder, Metric::azimuth, unit.wheel(), 0});
            // Its turning, not each of its places: that is one message, and whoever draws it turns it smoothly.
            if (unit.model().ship.radarTurns > 0) values.push_back({Part::primaryRadar1, Metric::azimuthRate, 2 * flight::kPi * ship->radarTurns(), 0});
        }
        bool moved = parts_.size() != values.size();
        parts_.resize(values.size());
        for (std::size_t i = 0; i < values.size(); ++i) {
            auto& parameter = parts_[i];
            parameter.partAttachedTo = static_cast<u16>(values[i].to);
            if (!std::holds_alternative<rpr::ArticulatedPartsStruct>(parameter.parameterValue)) parameter.parameterValue = rpr::ArticulatedPartsStruct {};
            auto& part = std::get<rpr::ArticulatedPartsStruct>(parameter.parameterValue);
            part.classVal = values[i].part;
            part.typeMetric = values[i].metric;
            if (std::abs(values[i].value - double(part.value)) < kPartStep && !(values[i].value == 0 && part.value != 0)) continue;
            part.value = static_cast<f32>(values[i].value);
            ++parameter.articulatedParameterChange;
            moved = true;
        }
        if (moved) platform_->setNextArticulatedParametersArray(parts_);
    }

    void showLights(const surface::Unit& unit)
    {
        const bool on = unit.lights() == surface::Lights::normal && unit.powered(), dark = unit.lights() == surface::Lights::blackout && unit.powered();
        if (unit.model().vessel) {
            platform_->setNextNavigationLightsOn(on);
            platform_->setNextRunningLightsOn(on);
            platform_->setNextInteriorLightsOn(on);
            return;
        }
        platform_->setNextHeadLightsOn(on);
        platform_->setNextTailLightsOn(on);
        platform_->setNextBrakeLightsOn(unit.braking() && on);
        platform_->setNextBlackOutLightsOn(dark);
        platform_->setNextBlackOutBrakeLightsOn(unit.braking() && dark);
    }

    void showDamage(const surface::Unit& unit)
    {
        const double damage = unit.damage();
        platform_->setNextDamageState(damage >= 0.95   ? rpr::DamageStatusEnum32::destroyed
                                      : damage >= 0.4  ? rpr::DamageStatusEnum32::moderateDamage
                                      : damage >= 0.05 ? rpr::DamageStatusEnum32::slightDamage
                                                       : rpr::DamageStatusEnum32::noDamage);
        platform_->setNextFlamesPresent(unit.burning());
        platform_->setNextSmokePlumePresent(unit.burning());
        bool moves = false;
        for (const surface::Shaft& s : unit.shafts()) moves = moves || s.running;
        platform_->setNextImmobilized(!moves || unit.lost() || (unit.model().car.tracked && unit.has(surface::Failure::trackLost)));
    }

    std::shared_ptr<Platform<Base>> platform_;
    std::shared_ptr<sen::NativeObject> object_;
    rpr::ArticulatedParameterStructLengthlessArray parts_;
};

} // namespace

std::unique_ptr<SurfaceEntity> makeEntity(const std::string& name, const std::array<int, 7>& type, bool vessel, const std::string& marking, Team team, std::uint16_t number)
{
    if (vessel) return std::make_unique<Shown<rpr::SurfaceVesselBase<>>>(name, typeOf(type), marking, team, number);
    return std::make_unique<Shown<rpr::GroundVehicleBase<>>>(name, typeOf(type), marking, team, number);
}

} // namespace talos
