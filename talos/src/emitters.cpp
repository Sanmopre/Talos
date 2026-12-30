#include "emitters.h"

#include "by_name.h"
#include "convert.h"

#include "rpr/rpr-der_v2.0.xml.h"

#include <algorithm>
#include <cmath>

namespace talos {

namespace {

// Classes of the FOM that are published here. All they do is hold their values.
template <typename Base>
class Published final : public Base {
    SEN_NOCOPY_NOMOVE(Published)

public:
    using Base::Base;
    ~Published() override = default;
};
using System = Published<rpr::EmitterSystemBase<rpr::EmbeddedSystemBase<>>>;
using Radar = Published<rpr::RadarBeamBase<rpr::EmitterBeamBase<>>>;
using Jammer = Published<rpr::JammerBeamBase<rpr::EmitterBeamBase<>>>;

constexpr double kBand = 9.5e9, kBandwidth = 5e8; // Hz: somewhere in the X band, for all of ours

// The FOM tells how strongly a beam radiates, not how far it sees. These go together as in the equation of radar: a range of 90 km takes
// 100 dBm, and a jammer of 80 dBm hides its aircraft until 15 km.
constexpr double kUsualRange = 90000, kUsualPower = 100;
constexpr double kUsualBurn = 15000, kUsualNoise = 80;
double powerOfRange(double range) { return kUsualPower + 40 * std::log10(range / kUsualRange); }
double rangeOfPower(double power) { return power > 0 ? flight::clamp(kUsualRange * std::pow(10, (power - kUsualPower) / 40), 1000, 500000) : kUsualRange; }
double powerOfBurn(double burn) { return kUsualNoise - 20 * std::log10(burn / kUsualBurn); }
double burnOfPower(double power) { return power > 0 ? flight::clamp(kUsualBurn * std::pow(10, (kUsualNoise - power) / 20), 100, 200000) : kUsualBurn; }

bool isOurs(const sen::Object* object)
{
    return dynamic_cast<const System*>(object) || dynamic_cast<const Radar*>(object) || dynamic_cast<const Jammer*>(object);
}

// Reads a property by its name. An object that comes from a recording has no C++ class.
template <typename T>
T read(const sen::Object& object, const char* name)
{
    const sen::Property* property = object.getClass()->searchPropertyByName(name);
    return property ? sen::toValue<T>(object.getPropertyUntyped(property)) : T {};
}

bool searches(rpr::BeamFunctionCodeEnum8 function)
{
    using F = rpr::BeamFunctionCodeEnum8;
    return function != F::jammer && function != F::iff && function != F::navigationalOrWeather && function != F::meteorological &&
           function != F::dataTransmission && function != F::navigationalDirectionalBeacon;
}

std::vector<std::string> namesOf(const rpr::RTIobjectIdArray& ids) { return {ids.begin(), ids.end()}; }

rpr::RTIobjectIdArray idsOf(const std::vector<std::string>& names)
{
    rpr::RTIobjectIdArray ids;
    for (const std::string& name : names) ids.push_back(name);
    return ids;
}

} // namespace

Emitters::Emitters(sen::kernel::KernelApi& api, const std::string& bus)
    : bus_(api.getSource(bus)),
      systems_(api.selectFrom<sen::Object>(bus, "SELECT rpr.EmitterSystem FROM " + bus)),
      beams_(api.selectFrom<sen::Object>(bus, "SELECT rpr.EmitterBeam FROM " + bus))
{
}

Emitters::~Emitters() = default;

template <typename Class, typename... Args>
std::shared_ptr<Class> Emitters::keep(const std::string& name, Args&&... args)
{
    if (leaving_.count(name)) return nullptr;
    kept_.insert(name);
    if (const auto it = shown_.find(name); it != shown_.end()) return std::static_pointer_cast<Class>(it->second);
    auto object = std::make_shared<Class>(name, std::forward<Args>(args)...);
    shown_[name] = object;
    return object;
}

void Emitters::update(flight::Fleet& fleet)
{
    show(fleet);
    listen(fleet);
}

void Emitters::clear()
{
    for (const auto& [name, object] : shown_) bus_->remove(object), leaving_.insert(name);
    shown_.clear();
}

void Emitters::show(const flight::Fleet& fleet)
{
    const auto before = shown_;
    kept_.clear();
    for (const auto& [name, aircraft] : fleet.aircraft()) {
        const flight::Model& model = aircraft->model();
        // The FOM wants the number of the aircraft too, but whoever uses that has it from the rpr.Aircraft.
        if (model.radar.range > 0)
            if (const auto system = keep<System>(name + "_radar", rpr::EntityIdentifierStruct {}, name, byName<rpr::EmitterTypeEnum16>(model.radar.type), rpr::Octet {1}))
                system->setNextEmitterFunctionCode(rpr::EmitterFunctionEnum8::multiFunction);
        if (model.jammer.burnThrough > 0)
            if (const auto system = keep<System>(name + "_jammer", rpr::EntityIdentifierStruct {}, name, byName<rpr::EmitterTypeEnum16>(model.jammer.type), rpr::Octet {2}))
                system->setNextEmitterFunctionCode(rpr::EmitterFunctionEnum8::jamming);
    }
    for (const flight::RadarBeam& b : fleet.radars().radars()) {
        const auto beam = keep<Radar>(b.id, rpr::Octet {1}, b.host + "_radar");
        if (!beam) continue;
        const flight::SensorPicture& now = fleet.radars().picture(b.host);
        const bool locked = !b.tracks.empty();
        beam->setNextBeamFunctionCode(locked ? rpr::BeamFunctionCodeEnum8::tracking : rpr::BeamFunctionCodeEnum8::search);
        beam->setNextBeamParameterIndex(rpr::UnsignedInteger16(locked ? 2 : 1));
        beam->setNextEffectiveRadiatedPower(static_cast<f32>(powerOfRange(b.range)));
        beam->setNextEmissionFrequency(static_cast<f32>(kBand));
        beam->setNextFrequencyRange(static_cast<f32>(kBandwidth));
        beam->setNextPulseRepetitionFrequency(static_cast<f32>(locked ? 100000 : 10000));
        beam->setNextPulseWidth(1.0f);
        // Where it looks, from the nose of the aircraft: a sector from side to side, or whom it is locked on.
        constexpr double kNarrow = 2 * flight::kDeg;
        beam->setNextBeamAzimuthCenter(static_cast<f32>(locked ? std::round(now.beam / flight::kDeg) * flight::kDeg : b.centre));
        beam->setNextBeamAzimuthSweep(static_cast<f32>(locked ? kNarrow : b.side));
        beam->setNextBeamElevationCenter(static_cast<f32>(0.5 * (b.low + b.high)));
        beam->setNextBeamElevationSweep(static_cast<f32>(0.5 * (b.high - b.low)));
        beam->setNextTrackObjectIdentifiers(idsOf(b.tracks));
        beam->setNextHighDensityTrack(false);
    }
    for (const flight::JammerBeam& b : fleet.radars().jammers()) {
        const auto beam = keep<Jammer>(b.id, rpr::Octet {1}, b.host + "_jammer");
        if (!beam) continue;
        beam->setNextBeamFunctionCode(rpr::BeamFunctionCodeEnum8::jammer);
        beam->setNextBeamParameterIndex(rpr::UnsignedInteger16(1));
        beam->setNextEffectiveRadiatedPower(static_cast<f32>(powerOfBurn(b.burnThrough)));
        beam->setNextEmissionFrequency(static_cast<f32>(kBand));
        beam->setNextFrequencyRange(static_cast<f32>(kBandwidth));
        beam->setNextBeamAzimuthSweep(static_cast<f32>(flight::kPi));
        beam->setNextBeamElevationSweep(static_cast<f32>(flight::kPi / 2));
        beam->setNextJammedObjectIdentifiers(idsOf(b.against));
        beam->setNextHighDensityJam(b.everybody);
    }

    leaving_.clear();
    for (auto it = shown_.begin(); it != shown_.end();) {
        if (kept_.count(it->first)) {
            if (!before.count(it->first)) bus_->add(it->second);
            ++it;
            continue;
        }
        // One with the same name has to wait until everybody knows that this one is gone.
        leaving_.insert(it->first);
        bus_->remove(it->second);
        it = shown_.erase(it);
    }
}

void Emitters::listen(flight::Fleet& fleet) const
{
    std::map<std::string, std::string> hosts; // of the systems of others
    for (const auto& object : systems_->list.getUntypedObjects())
        if (!isOurs(object.get())) hosts[object->getName()] = read<std::string>(*object, "hostObjectIdentifier");
    std::vector<flight::RadarBeam> radars;
    std::vector<flight::JammerBeam> jammers;
    for (const auto& object : beams_->list.getUntypedObjects()) {
        if (isOurs(object.get())) continue;
        const auto host = hosts.find(read<std::string>(*object, "emitterSystemIdentifier"));
        if (host == hosts.end()) continue;
        const double power = double(read<rpr::PowerRatioDecibelMilliwattFloat32>(*object, "effectiveRadiatedPower"));
        if (object->getClass()->isSameOrInheritsFrom(std::string("rpr.JammerBeam"))) {
            flight::JammerBeam& jammer = jammers.emplace_back();
            jammer.id = object->getName();
            jammer.host = host->second;
            jammer.burnThrough = burnOfPower(power);
            jammer.everybody = read<bool>(*object, "highDensityJam");
            jammer.against = namesOf(read<rpr::RTIobjectIdArray>(*object, "jammedObjectIdentifiers"));
        } else if (object->getClass()->isSameOrInheritsFrom(std::string("rpr.RadarBeam")) && searches(read<rpr::BeamFunctionCodeEnum8>(*object, "beamFunctionCode"))) {
            flight::RadarBeam& radar = radars.emplace_back();
            radar.id = object->getName();
            radar.host = host->second;
            radar.range = rangeOfPower(power);
            radar.tracks = namesOf(read<rpr::RTIobjectIdArray>(*object, "trackObjectIdentifiers"));
            // The narrow beam of a lock counts for whom it is locked on, wherever they are. A sector without a width is the whole sky.
            const auto angle = [&](const char* name) {
                const double value = double(read<rpr::AngleRadianFloat32>(*object, name).get());
                return std::isfinite(value) ? value : 0;
            };
            if (const double side = angle("beamAzimuthSweep"); radar.tracks.empty() && side > 0) radar.centre = angle("beamAzimuthCenter"), radar.side = side;
            if (const double up = angle("beamElevationSweep"); radar.tracks.empty() && up > 0) {
                radar.low = angle("beamElevationCenter") - up;
                radar.high = angle("beamElevationCenter") + up;
            }
        }
    }
    fleet.setOtherEmitters(std::move(radars), std::move(jammers));
}

} // namespace talos
