#pragma once

#include "stl/talos/talos.stl.h"

#include "flight/math.h"

#include "rpr/rpr-communication_v2.0.xml.h"

#include "sen/core/obj/subscription.h"
#include "sen/kernel/component_api.h"

#include <cstdint>
#include <deque>
#include <map>
#include <memory>
#include <string>

namespace talos {

class RadioEntity;

// Who has a radio here, and where.
struct RadioPlace {
    std::uint16_t number = 0; // of its rpr.Aircraft
    flight::GeoPoint position;
};

// The radios of our aircraft and of the room as rpr.RadioTransmitter, and what is heard of those of other programs.
class Radios final : public RadioManagerBase {
    SEN_NOCOPY_NOMOVE(Radios)

public:
    Radios(const std::string& name, sen::kernel::KernelApi& api, const std::string& signalBus, double frequencyMHz);
    ~Radios() override;

    // Lets time pass. `flying` are all who have a radio now; `here` is whether we are on the buses at all.
    void update(const std::map<std::string, RadioPlace>& flying, bool here, double passed);

protected:
    Reply tuneImpl(f64 frequencyMHz) override;
    Reply transmitImpl(const std::string& from, const std::string& call, f64 seconds, const std::string& sound, bool last) override;

private:
    struct Radio;
    struct Heard;

    void keep(const std::map<std::string, RadioPlace>& flying, bool here);
    void speak(Radio& radio, double passed);
    void listen(double passed);
    void hear(Heard& heard, const sen::VarList& arguments);
    void pass(Heard& heard, bool last);

    std::shared_ptr<sen::ObjectSource> bus_;
    std::shared_ptr<sen::Subscription<sen::Object>> transmitters_;
    std::string room_; // the name of its radio, which no other program has
    std::map<std::string, Radio> radios_; // by the name of the aircraft; the room has none
    std::map<const sen::Object*, std::unique_ptr<Heard>> heard_;
    std::map<std::string, double> said_; // the calls that are over, and when
    double time_ = 0, sinceStations_ = 0;
};

} // namespace talos
