#pragma once

#include "stl/talos/talos.stl.h"

#include "flight/fleet.h"

#include "netn_tools.h"

#include "netn/netn-physical.xml.h"

#include <cstdint>
#include <string>
#include <vector>

namespace talos {

// Who an aircraft is for the others. It keeps this when another program takes it over.
struct Identity {
    Id id;
    rpr::EntityIdentifierStruct number;
};

// The aircraft as the rest of the simulation sees it: the rpr.Aircraft of NETN, which also has a UUID for orders and handovers, with
// everything JSBSim knows about it.
class Entity final : public netn::NETNAircraftBase<> {
    SEN_NOCOPY_NOMOVE(Entity)

public:
    Entity(const flight::Aircraft& aircraft, Team team, const Identity& identity);
    ~Entity() override = default;

    Id id() const { return toId(getUniqueId()); }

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
