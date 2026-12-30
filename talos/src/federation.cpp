#include "federation.h"

#include <algorithm>
#include <set>
#include <stdexcept>
#include <utility>

namespace talos {

Program programOf(sen::kernel::KernelApi& api, const sen::Object& object)
{
    const auto* owner = api.fetchOwnerInfo(&object);
    return owner ? Program {owner->hostId, owner->processId} : Program {};
}

Federation::Federation(sen::kernel::KernelApi& api, const std::string& bus, const std::string& name)
    : bus_(api.getSource(bus)), us_(std::make_shared<Us>(name)), participants_(api.selectAllFrom<federation::ParticipantInterface>(bus))
{
    bus_->add(us_);
}

Federation::~Federation() = default;

bool Federation::update(sen::kernel::KernelApi& api)
{
    bool changed = false;
    std::set<const sen::Object*> here;
    for (federation::ParticipantInterface* participant : participants_->list.getObjects()) {
        const sen::Object& object = participant->asObject();
        if (object.getName() == us_->getName()) continue;
        here.insert(&object);
        if (others_.count(&object)) continue;
        Other other {object.getName(), programOf(api, object), {}};
        for (const Listener& listener : listeners_)
            for (auto& connection : listener(*participant, other.name)) other.connections.push_back(std::move(connection));
        others_.emplace(&object, std::move(other));
        changed = true;
    }
    for (auto it = others_.begin(); it != others_.end();) {
        if (here.count(it->first)) {
            ++it;
            continue;
        }
        it = others_.erase(it);
        changed = true;
    }
    return changed;
}

std::vector<std::string> Federation::others() const
{
    std::vector<std::string> names;
    for (const auto& [object, other] : others_) names.push_back(other.name);
    std::sort(names.begin(), names.end());
    return names;
}

bool Federation::has(const std::string& name) const
{
    return std::any_of(others_.begin(), others_.end(), [&](const auto& o) { return o.second.name == name; });
}

std::string Federation::in(const Program& program) const
{
    for (const auto& [object, other] : others_)
        if (other.program == program) return other.name;
    return {};
}

} // namespace talos
