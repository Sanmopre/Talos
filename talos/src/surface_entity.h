#pragma once

#include "stl/talos/types.stl.h"

#include "surface/ais.h"
#include "surface/unit.h"

#include "sen/core/obj/native_object.h"

#include <array>
#include <cstdint>
#include <memory>
#include <string>

namespace talos {

// A ship or a vehicle as the rest of the simulation sees it: an rpr.SurfaceVessel or an rpr.GroundVehicle with everything that is known about it.
class SurfaceEntity {
public:
    virtual ~SurfaceEntity() = default;

    // The position alone. Like the aircraft, our own units send it in every cycle: see entity.h.
    virtual void place(const surface::Motion& motion) = 0;
    // Engines, lights, damage, dust, turret and radar.
    virtual void show(const surface::Unit& unit) = 0;
    virtual const std::shared_ptr<sen::NativeObject>& object() const = 0;
};

std::unique_ptr<SurfaceEntity> makeEntity(const std::string& name, const std::array<int, 7>& type, bool vessel, const std::string& marking, Team team, std::uint16_t number);

} // namespace talos
