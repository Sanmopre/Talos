#pragma once

#include "stl/talos/talos.stl.h"

#include "entity.h"
#include "federation.h"

#include "flight/fleet.h"

#include "sen/core/obj/subscription.h"
#include "sen/kernel/component_api.h"

#include <array>
#include <functional>
#include <map>
#include <optional>
#include <memory>
#include <string>
#include <vector>

namespace talos {

class ContactImpl;

// A platform of another program with a UUID, so that others can name it and take it over.
struct Foreign {
    std::string name;
    Program program;       // where it comes from
    Identity identity;
    std::array<int, 7> type{};
    Team team = Team::neutral;
    bool aircraft = false;
    flight::Moment moment; // at `time`
    flight::Vec3 acceleration;
    sen::TimeStamp time;
};

// Finds the platforms that other programs publish on the platform bus, and shows each as a talos.Contact.
class Contacts {
public:
    Contacts(sen::kernel::KernelApi& api, const std::string& platformBus, const std::string& contactBus);
    ~Contacts();
    SEN_NOCOPY_NOMOVE(Contacts)

    // Works out where everybody is at `time`.
    // `federateOf` tells whom to ask for one, or nothing if it cannot be taken over.
    void update(sen::kernel::KernelApi& api, sen::TimeStamp time, bool show, const std::function<std::string(const Foreign&)>& federateOf);

    bool has(const std::string& name) const;

    // Those with a UUID, as of the last update.
    std::optional<Foreign> find(const Id& id) const;
    std::optional<Foreign> findNamed(const std::string& name) const;

    // The same for the pilots, as of the last update. Somebody who is gone flies on for a moment here: another program may be taking over.
    const std::vector<flight::Visitor>& visitors() const { return visitors_; }

private:
    using Platforms = sen::Subscription<sen::Object>;

    std::shared_ptr<sen::ObjectSource> bus_;
    std::shared_ptr<Platforms> platforms_;
    std::map<const sen::Object*, std::shared_ptr<ContactImpl>> contacts_;
    std::vector<flight::Visitor> visitors_;
    struct Gone {
        flight::Visitor visitor;
        sen::TimeStamp since, time; // when it was seen last, and when it is at this place
    };
    std::vector<Gone> gone_;
    sen::TimeStamp time_; // of the last update
};

} // namespace talos
