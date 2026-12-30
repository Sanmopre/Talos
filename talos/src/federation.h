#pragma once

#include "federation/federation.xml.h"

#include "sen/core/obj/connection_guard.h"
#include "sen/core/obj/subscription.h"
#include "sen/kernel/component_api.h"

#include <functional>
#include <map>
#include <memory>
#include <string>
#include <vector>

namespace talos {

// The program that an object comes from. All zeros for this one.
struct Program {
    std::uint32_t host = 0, process = 0;
    bool operator==(const Program& other) const { return host == other.host && process == other.process; }
};
Program programOf(sen::kernel::KernelApi& api, const sen::Object& object);

// We, among the programs that give orders and hand over aircraft with NETN. Each has a federation.Participant on the same bus, and says
// everything through it.
class Federation {
public:
    class Us final : public federation::ParticipantBase<> {
        SEN_NOCOPY_NOMOVE(Us)

    public:
        using ParticipantBase::ParticipantBase;
        ~Us() override = default;
    };
    // Gets somebody who has come, with their name, and connects to what they say.
    using Listener = std::function<std::vector<sen::ConnectionGuard>(federation::ParticipantInterface&, const std::string&)>;

    Federation(sen::kernel::KernelApi& api, const std::string& bus, const std::string& name);
    ~Federation();
    SEN_NOCOPY_NOMOVE(Federation)

    // To be called before the first update.
    void listen(Listener listener) { listeners_.push_back(std::move(listener)); }
    // Finds out who has come and who has left. Returns whether anybody did.
    bool update(sen::kernel::KernelApi& api);

    Us& us() { return *us_; }
    std::string name() const { return us_->getName(); }
    std::vector<std::string> others() const;
    bool has(const std::string& name) const;
    // The name of the participant in this program, or empty if it has none.
    std::string in(const Program& program) const;

private:
    struct Other {
        std::string name;
        Program program;
        std::vector<sen::ConnectionGuard> connections;
    };

    std::shared_ptr<sen::ObjectSource> bus_;
    std::shared_ptr<Us> us_;
    std::shared_ptr<sen::Subscription<federation::ParticipantInterface>> participants_;
    std::vector<Listener> listeners_;
    std::map<const sen::Object*, Other> others_;
};

} // namespace talos
