#pragma once

#include "iris_sight.h"

#include "stl/talos/cameras.stl.h"

#include "iris/feedback.stl.h"

#include "sen/core/obj/subscription.h"
#include "sen/kernel/component_api.h"

#include <map>
#include <memory>
#include <string>

namespace talos {

class SeenPlatform;

// Finds out whom the cameras can see: who is in the picture, and whether something is in the way.
class CameraWatch {
public:
    CameraWatch(sen::kernel::KernelApi& api, sen::NativeObject& owner, const std::string& platformBus, const std::string& irisBus, double perSecond);
    ~CameraWatch();
    SEN_NOCOPY_NOMOVE(CameraWatch)

    // Goes on by `seconds`. The new list, or nothing if it is not time for one.
    std::optional<CameraSightList> update(sen::TimeStamp now, double seconds, const CameraList& cameras, const SensorList& sensors);

private:
    std::shared_ptr<sen::Subscription<sen::Object>> platforms_;
    std::shared_ptr<sen::Subscription<iris::ViewFeedbackInterface>> feedback_;
    std::map<const sen::Object*, std::unique_ptr<SeenPlatform>> seen_;
    flight::Sight sight_;
    IrisSight iris_;
    double untilNext_ = 0; // s
};

} // namespace talos
