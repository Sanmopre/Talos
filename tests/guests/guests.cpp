#include "stl/guests/guests.stl.h"

#include "rpr/rpr-communication_v2.0.xml.h"
#include "rpr/rpr-der_v2.0.xml.h"
#include "rpr/rpr-physical_v2.0.xml.h"

#include "sen/kernel/component_api.h"
#include "sen/util/dr/settable_dead_reckoner.h"

#include <cmath>
#include <functional>
#include <map>
#include <memory>

namespace guests {

namespace {

constexpr double kRad = 3.14159265358979323846 / 180, kFoot = 0.3048, kKnot = 1852.0 / 3600, kEarth = 6371000;

// A platform of one class of the FOM that is moved along.
struct Mover {
    std::shared_ptr<sen::NativeObject> object;
    std::function<void(const sen::util::GeodeticSituation&)> show;
    Guest state;
};

template <typename Base>
class Platform final : public Base {
    SEN_NOCOPY_NOMOVE(Platform)

public:
    Platform(const Guest& guest, const rpr::EntityTypeStruct& type, std::uint16_t number)
        : Base(guest.name, type, identifier(number), type),
          spatial_(*this, {0.5, 0.05f, sen::util::ReferenceSystem::world})
    {
        rpr::MarkingStruct marking;
        marking.markingEncodingType = rpr::MarkingEncodingEnum8::ascii;
        for (std::size_t i = 0; i < 11; ++i)
            marking.markingData.push_back(i < guest.marking.size() ? static_cast<u8>(guest.marking[i]) : u8 {0});
        this->setNextMarking(marking);
        this->setNextForceIdentifier(static_cast<rpr::ForceIdentifierEnum8>(guest.force));
    }
    ~Platform() override = default;

    void show(const sen::util::GeodeticSituation& situation) { spatial_.setSpatial(situation); }

private:
    static rpr::EntityIdentifierStruct identifier(std::uint16_t number)
    {
        rpr::EntityIdentifierStruct id;
        id.federateIdentifier.siteID = 2;
        id.federateIdentifier.applicationID = 1;
        id.entityNumber = number;
        return id;
    }

    sen::util::SettableDeadReckoner<rpr::BaseEntityBase<>> spatial_;
};

template <typename Base>
Mover make(const Guest& guest, std::uint8_t domain, std::uint16_t number)
{
    rpr::EntityTypeStruct type;
    type.entityKind = 1;
    type.domain = domain;
    type.countryCode = 225;
    type.category = 1;
    auto platform = std::make_shared<Platform<Base>>(guest, type, number);
    return {platform, [p = platform.get()](const auto& situation) { p->show(situation); }, guest};
}

Mover make(const Guest& guest, std::uint16_t number)
{
    switch (guest.kind) {
    case Kind::groundVehicle: return make<rpr::GroundVehicleBase<>>(guest, 1, number);
    case Kind::amphibiousVehicle: return make<rpr::AmphibiousVehicleBase<>>(guest, 1, number);
    case Kind::surfaceVessel: return make<rpr::SurfaceVesselBase<>>(guest, 3, number);
    case Kind::submersibleVessel: return make<rpr::SubmersibleVesselBase<>>(guest, 4, number);
    case Kind::spacecraft: return make<rpr::SpacecraftBase<>>(guest, 5, number);
    case Kind::multiDomainPlatform: return make<rpr::MultiDomainPlatformBase<>>(guest, 0, number);
    default: return make<rpr::AircraftBase<>>(guest, 2, number);
    }
}

class Transponder final : public rpr::NatoIFFTransponderBase<> {
    SEN_NOCOPY_NOMOVE(Transponder)

public:
    using NatoIFFTransponderBase::NatoIFFTransponderBase;
    ~Transponder() override = default;
};

class Radio final : public rpr::RadioTransmitterBase<> {
    SEN_NOCOPY_NOMOVE(Radio)

public:
    using RadioTransmitterBase::RadioTransmitterBase;
    ~Radio() override = default;

    double left = 0;       // s of the tone
    std::uint32_t sent = 0; // samples

    void sing(double dt)
    {
        constexpr int kPacket = 320;
        const bool on = left > 0;
        setNextTransmitterOperationalStatus(on ? rpr::TransmitterOperationalStatusEnum8::onAndTransmitting : rpr::TransmitterOperationalStatusEnum8::onButNotTransmitting);
        if (!on) return;
        left -= dt;
        for (due_ += dt; due_ > 0; due_ -= kPacket / 16000.0) {
            rpr::AudioDataTypeStruct audio;
            audio.streamTag = 7;
            audio.encodingType = rpr::EncodingTypeEnum32::encoding16BitLinearPcm;
            audio.sampleRate = 16000;
            audio.sampleCount = kPacket;
            audio.dataLength = 16 * kPacket;
            for (int i = 0; i < kPacket; ++i, ++sent) {
                const auto sample = static_cast<std::int16_t>(16000 * std::sin(2 * 3.14159265358979 * 440 * sent / 16000));
                audio.data.push_back(static_cast<u8>(sample >> 8 & 255));
                audio.data.push_back(static_cast<u8>(sample & 255));
            }
            encodedAudioRadioSignal(audio);
        }
    }

private:
    double due_ = 0;
};

} // namespace

class GuestHostImpl final : public GuestHostBase {
    SEN_NOCOPY_NOMOVE(GuestHostImpl)

public:
    using GuestHostBase::GuestHostBase;
    ~GuestHostImpl() override = default;

    void registered(sen::kernel::RegistrationApi& api) override
    {
        bus_ = api.getSource(getEntityBus());
        std::uint16_t number = 0;
        for (const Guest& guest : getGuests()) movers_[guest.name] = make(guest, ++number);
    }

    void update(sen::kernel::RunApi& api) override
    {
        const double dt = time_ == sen::TimeStamp {} ? 0 : (api.getTime() - time_).toSeconds();
        const bool first = time_ == sen::TimeStamp {};
        time_ = api.getTime();
        for (auto& [name, m] : movers_) {
            Guest& s = m.state;
            const double v = s.speedKt * kKnot, heading = s.headingDeg * kRad, turn = s.turnDegPerS * kRad;
            s.latitudeDeg += v * dt * std::cos(heading + turn * dt / 2) / kEarth / kRad;
            s.longitudeDeg += v * dt * std::sin(heading + turn * dt / 2) / kEarth / kRad / std::cos(s.latitudeDeg * kRad);
            s.headingDeg = std::fmod(s.headingDeg + s.turnDegPerS * dt + 360, 360);
            const double h = s.headingDeg * kRad;
            sen::util::GeodeticSituation g;
            g.timeStamp = time_;
            g.worldLocation = {s.latitudeDeg, s.longitudeDeg, s.altitudeFt * kFoot};
            g.orientation = {static_cast<f32>(h), 0.0f, 0.0f};
            g.velocityVector = {static_cast<f32>(v * std::cos(h)), static_cast<f32>(v * std::sin(h)), 0.0f};
            g.angularVelocity = {0.0f, 0.0f, static_cast<f32>(turn)};
            g.accelerationVector = {static_cast<f32>(-v * turn * std::sin(h)), static_cast<f32>(v * turn * std::cos(h)), 0.0f};
            m.show(g);
            if (first) bus_->add(m.object);
        }
        for (auto& [name, radio] : radios_) radio->sing(dt);
    }

protected:
    void leaveImpl(const std::string& name) override
    {
        const auto it = movers_.find(name);
        if (it == movers_.end()) return;
        bus_->remove(it->second.object);
        movers_.erase(it);
    }

    void answerImpl(const std::string& name, u16 squawk, u16 secret) override
    {
        auto& t = transponders_[name];
        const bool fresh = !t;
        if (fresh) t = std::make_shared<Transponder>(name + "_transponder", rpr::EntityIdentifierStruct {}, name, rpr::IffSystemNameEnum16::markXII, rpr::IffSystemTypeEnum16::markTransponder);
        t->setNextSystemIsOn(true);
        t->setNextSystemIsOperational(true);
        t->setNextSystemMode(rpr::IffSystemModeEnum8::normal);
        t->setNextMode3AIsOn(true);
        t->setNextMode3ACode(squawk);
        t->setNextMode5CIsOn(true);
        t->setNextMode5CAltitudeAvailable(true);
        t->setNextMode5CAltitude(210);
        t->setNextMode4IsOn(true);
        t->setNextMode4PseudoCryptoAvailable(true);
        t->setNextMode4PseudoCrypto(secret);
        if (fresh) bus_->add(t);
    }

    void speakImpl(const std::string& name, f64 frequencyMHz, f64 seconds) override
    {
        auto& radio = radios_[name];
        const bool fresh = !radio;
        if (fresh) radio = std::make_shared<Radio>(name + "_voice", rpr::EntityIdentifierStruct {}, name, 1, rpr::RadioTypeStruct {});
        radio->setNextFrequency(static_cast<u64>(std::llround(frequencyMHz * 1e6)));
        radio->left = seconds;
        if (fresh) bus_->add(radio);
    }

private:
    std::shared_ptr<sen::ObjectSource> bus_;
    std::map<std::string, Mover> movers_;
    std::map<std::string, std::shared_ptr<Transponder>> transponders_;
    std::map<std::string, std::shared_ptr<Radio>> radios_;
    sen::TimeStamp time_;
};

SEN_EXPORT_CLASS(GuestHostImpl)

} // namespace guests
