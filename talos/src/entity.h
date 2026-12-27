#pragma once

#include "stl/talos/talos.stl.h"

#include "flight/fleet.h"

#include "rpr/rpr-physical_v2.0.xml.h"

#include <cstdint>
#include <string>
#include <vector>

namespace talos {

// The aircraft as the rest of the simulation sees it: an rpr.Aircraft with everything JSBSim knows about it.
class Entity final : public rpr::AircraftBase<> {
    SEN_NOCOPY_NOMOVE(Entity)

public:
    Entity(const flight::Aircraft& aircraft, Team team, std::uint16_t number);
    ~Entity() override = default;

    // Copies the state of the aircraft, which is `late` seconds old.
    //
    // The position goes out every time, though receivers extrapolate. They cannot know when it was sent, only when they noticed it, which is
    // up to a frame later, or 4 m at 250 m/s. Sent now and then, each aircraft gets such an error of its own, which stays until its next
    // position: wingmen drift about by metres. Sent every time, and by all together, the error is small, short, and the same for all.
    void show(const flight::Aircraft& aircraft, double late);

    // Tells the entity bus that the aircraft fired a missile or a burst of bullets, of which this is the first.
    void tellFire(const flight::Shot& first);

    // The moving parts as they were published last.
    PartList parts() const;

private:
    void showParts(const flight::Aircraft& aircraft);
    void showDamage(const flight::Systems& systems);
    void showEngines(const flight::State& state);

    std::vector<std::string> names_;
    rpr::ArticulatedParameterStructLengthlessArray parts_;
};

} // namespace talos
