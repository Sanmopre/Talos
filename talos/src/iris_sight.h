#pragma once

#include "flight/sight.h"

#include "ig_interface/request_manager.stl.h"

#include "sen/core/obj/native_object.h"
#include "sen/core/obj/subscription.h"
#include "sen/kernel/component_api.h"

#include <memory>
#include <string>

namespace talos {

// Has Iris tell who sees whom, with requestSegmentLineOfSight of its RequestManager: mountains, buildings and trees are in the way, and
// other entities are not. Never more than so many questions a second, and none while there is no Iris.
class IrisSight {
public:
    // The answers arrive in the thread of `owner`, and no more once that is gone. It has to own this and `sight`.
    IrisSight(sen::kernel::KernelApi& api, sen::NativeObject& owner, flight::Sight& sight, const std::string& bus, double perSecond);
    SEN_NOCOPY_NOMOVE(IrisSight)

    void update(double seconds);

private:
    sen::NativeObject& owner_;
    flight::Sight& sight_;
    double perSecond_, budget_ = 0;
    std::shared_ptr<sen::Subscription<ig_interface::RequestManagerInterface>> managers_;
};

} // namespace talos
