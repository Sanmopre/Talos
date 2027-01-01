#pragma once

#include "flight/carrier.h"

#include "ig_interface/request_manager.stl.h"
#include "rpr/rpr-physical_v2.0.xml.h"

#include "sen/core/obj/native_object.h"
#include "sen/core/obj/subscription.h"
#include "sen/kernel/component_api.h"

#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace talos {

// A carrier as the rest of the simulation sees it: an rpr.SurfaceVessel whose elevators, deflectors, shuttles and wires move.
class CarrierEntity final : public rpr::SurfaceVesselBase<> {
    SEN_NOCOPY_NOMOVE(CarrierEntity)

public:
    CarrierEntity(std::shared_ptr<const flight::Carrier> ship, std::uint16_t number);
    ~CarrierEntity() override = default;

    void show(double late);

private:
    std::shared_ptr<const flight::Carrier> ship_;
    rpr::ArticulatedParameterStructLengthlessArray parts_;
};

// Has Iris measure the decks with requestHatHot of its RequestManager: how high the deck is there, as it shows it on its waves. Aircraft
// that come down or roll ask at each of their wheels in every step.
class DeckMeasure {
public:
    // The answers arrive in the thread of `owner`, and no more once that is gone.
    DeckMeasure(sen::kernel::KernelApi& api, sen::NativeObject& owner, const std::string& bus);
    SEN_NOCOPY_NOMOVE(DeckMeasure)

    void update(const std::shared_ptr<flight::Carrier>& ship, double seconds, const std::vector<flight::GeoPoint>& wheels);

private:
    sen::NativeObject& owner_;
    std::shared_ptr<sen::Subscription<ig_interface::RequestManagerInterface>> managers_;
};

} // namespace talos
