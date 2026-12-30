#pragma once

#include "stl/talos/talos.stl.h"

#include "flight/fleet.h"

#include "rpr/rpr-physical_v2.0.xml.h"

#include "sen/core/obj/subscription.h"
#include "sen/kernel/component_api.h"

#include <cstdint>
#include <map>
#include <memory>
#include <string>
#include <vector>

namespace talos {

class ContactImpl;

// Finds the platforms that other programs publish on the platform bus, and shows each as a talos.Contact.
class Contacts {
public:
    // Transponders come from the signal bus. `friendly` is the secret answer that makes somebody a friend.
    Contacts(sen::kernel::KernelApi& api, const std::string& platformBus, const std::string& signalBus, const std::string& contactBus, std::uint16_t friendly);
    ~Contacts();
    SEN_NOCOPY_NOMOVE(Contacts)

    // Works out where everybody is at `time`.
    void update(sen::kernel::KernelApi& api, sen::TimeStamp time, bool show);

    // Whether somebody is blue only if the transponder proves it.
    void trustTransponders(bool only) { transpondersOnly_ = only; }

    bool has(const std::string& name) const;

    // The same for the pilots, as of the last update.
    const std::vector<flight::Visitor>& visitors() const { return visitors_; }

private:
    using Platforms = sen::Subscription<sen::Object>;

    std::shared_ptr<sen::ObjectSource> bus_;
    std::shared_ptr<Platforms> platforms_;
    std::map<const sen::Object*, std::shared_ptr<ContactImpl>> contacts_;
    std::vector<flight::Visitor> visitors_;
    std::shared_ptr<Platforms> transponders_;
    std::uint16_t friendly_;
    bool transpondersOnly_ = false;
};

} // namespace talos
