#include "iris_sight.h"

#include <algorithm>
#include <stdexcept>

namespace talos {

namespace {

ig_interface::RequestPosition positionOf(const flight::GeoPoint& point)
{
    ig_interface::GeodeticSituation situation;
    situation.position.lat = point.lat;
    situation.position.lon = point.lon;
    situation.position.alt = point.alt;
    return situation;
}

ig_interface::MaterialMask opaque()
{
    ig_interface::MaterialMask mask;
    mask.solidGround = mask.softGround = mask.building = mask.biomeTree = mask.water = true;
    return mask;
}

} // namespace

IrisSight::IrisSight(sen::kernel::KernelApi& api, sen::NativeObject& owner, flight::Sight& sight, const std::string& bus, double perSecond)
    : owner_(owner), sight_(sight), perSecond_(perSecond), managers_(api.selectAllFrom<ig_interface::RequestManagerInterface>(bus))
{
    if (!(perSecond >= 0 && perSecond <= 1000)) throw std::runtime_error("sightQuestionsPerSecond has to be between 0 and 1000");
}

void IrisSight::update(double seconds)
{
    if (perSecond_ <= 0 || managers_->list.getObjects().empty()) return;
    // What was not used in quiet moments is not saved up for a burst.
    budget_ = std::min(budget_ + perSecond_ * seconds, std::max(1.0, 0.1 * perSecond_));
    const auto lines = sight_.ask(static_cast<std::size_t>(budget_));
    budget_ -= static_cast<double>(lines.size());
    auto* iris = *managers_->list.getObjects().begin();
    for (const flight::Sightline& line : lines)
        iris->requestSegmentLineOfSight(positionOf(line.from), positionOf(line.to), opaque(), ig_interface::CoordinateSystemType::geodetic,
                                        {&owner_, [this, id = line.id](const sen::MethodResult<ig_interface::LineOfSightResponseList>& answer) {
            const bool known = answer.isOk() && !answer.getValue().empty();
            sight_.learn(id, known ? std::optional<bool>(answer.getValue().front().visible) : std::nullopt);
        }});
}

} // namespace talos
