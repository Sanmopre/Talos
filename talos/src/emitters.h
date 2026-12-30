#pragma once

#include "flight/fleet.h"

#include "sen/core/obj/object.h"
#include "sen/core/obj/object_source.h"
#include "sen/core/obj/subscription.h"
#include "sen/kernel/component_api.h"

#include <map>
#include <memory>
#include <set>
#include <string>

namespace talos {

// The radars and jammers on the bus where simulators tell each other about them, as the RPR FOM has them: an rpr.EmitterSystem for each
// device, and an rpr.RadarBeam or rpr.JammerBeam for as long as it radiates.
class Emitters {
public:
    Emitters(sen::kernel::KernelApi& api, const std::string& bus);
    ~Emitters();
    SEN_NOCOPY_NOMOVE(Emitters)

    // Shows ours, and tells the fleet about those of others.
    void update(flight::Fleet& fleet);
    // Takes ours off the bus. They come back with the next update.
    void clear();

private:
    using ObjectPtr = std::shared_ptr<sen::NativeObject>;

    // The object with this name, new if need be. Nothing while an old one with the same name is still leaving.
    template <typename Class, typename... Args>
    std::shared_ptr<Class> keep(const std::string& name, Args&&... args);
    void show(const flight::Fleet& fleet);
    void listen(flight::Fleet& fleet) const;

    std::shared_ptr<sen::ObjectSource> bus_;
    std::shared_ptr<sen::Subscription<sen::Object>> systems_, beams_;
    std::map<std::string, ObjectPtr> shown_;
    std::set<std::string> kept_, leaving_;
};

} // namespace talos
