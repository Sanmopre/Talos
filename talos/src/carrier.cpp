#include "carrier.h"

#include "convert.h"

#include <cmath>
#include <utility>

namespace talos {

namespace {

constexpr double kPartStep = 0.0005; // of the full travel: what moves less is not worth a message

using Part = rpr::ArticulatedPartsTypeEnum32;
using Metric = rpr::ArticulatedTypeMetricEnum32;

// CVN-68 in the numbers of SISO.
rpr::EntityTypeStruct typeOfNimitz()
{
    rpr::EntityTypeStruct t;
    t.entityKind = 1, t.domain = 3, t.countryCode = 225, t.category = 1, t.subcategory = 1, t.specific = 1, t.extra = 0;
    return t;
}

// The FOM has two of each, and a carrier four: the third and the fourth are the extension of the first and the second.
struct Place { Part part; Metric metric; };
constexpr Place kPlaces[] = {
    {Part::deckElevator1, Metric::position}, {Part::deckElevator2, Metric::position},
    {Part::jetBlastDeflector1, Metric::position}, {Part::jetBlastDeflector2, Metric::position},
    {Part::jetBlastDeflector1, Metric::extension}, {Part::jetBlastDeflector2, Metric::extension},
    {Part::catapult1, Metric::position}, {Part::catapult2, Metric::position}, {Part::catapult1, Metric::extension}, {Part::catapult2, Metric::extension},
    {Part::arrestorWires1, Metric::position}, {Part::arrestorWires2, Metric::position}, {Part::arrestorWires3, Metric::position},
    {Part::arrestorWires1, Metric::extension}};

std::vector<double> valuesOf(const flight::Carrier& ship)
{
    std::vector<double> v{ship.elevator(1), ship.elevator(2)};
    for (int i = 1; i <= 4; ++i) v.push_back(ship.catapult(i).deflector);
    for (int i = 1; i <= 4; ++i) v.push_back(ship.catapult(i).shuttle / ship.catapult(i).length());
    for (const flight::Carrier::Wire& w : ship.wires()) v.push_back(w.out / flight::Carrier::kWireRun);
    return v;
}

} // namespace

CarrierEntity::CarrierEntity(std::shared_ptr<const flight::Carrier> ship, std::uint16_t number)
    : SurfaceVesselBase(ship->name(), typeOfNimitz(), identifier(number), typeOfNimitz()), ship_(std::move(ship))
{
    for (const Place& place : kPlaces) {
        rpr::ArticulatedPartsStruct value;
        value.classVal = place.part;
        value.typeMetric = place.metric;
        rpr::ArticulatedParameterStruct parameter;
        parameter.partAttachedTo = 0;
        parameter.parameterValue = value;
        parts_.push_back(parameter);
    }
    setNextArticulatedParametersArray(parts_);
    setNextForceIdentifier(rpr::ForceIdentifierEnum8::friendly);
    setNextPowerPlantOn(true);
    show(0);
}

void CarrierEntity::show(double late)
{
    setNextSpatial(spatialOf({ship_->position(), ship_->velocity(), ship_->acceleration(), ship_->heading(), 0, 0, {}}, late));
    const std::vector<double> values = valuesOf(*ship_);
    bool moved = false;
    for (std::size_t i = 0; i < parts_.size(); ++i) {
        auto& part = std::get<rpr::ArticulatedPartsStruct>(parts_[i].parameterValue);
        const double shown = part.value;
        if (std::abs(values[i] - shown) < kPartStep && !(values[i] == 0 && shown != 0)) continue;
        part.value = static_cast<f32>(values[i]);
        ++parts_[i].articulatedParameterChange;
        moved = true;
    }
    if (moved) setNextArticulatedParametersArray(parts_);
}

DeckMeasure::DeckMeasure(sen::kernel::KernelApi& api, sen::NativeObject& owner, const std::string& bus)
    : owner_(owner), managers_(api.selectAllFrom<ig_interface::RequestManagerInterface>(bus))
{
}

void DeckMeasure::update(const std::shared_ptr<flight::Carrier>& ship, double seconds, const std::vector<flight::GeoPoint>& wheels)
{
    if (managers_->list.getObjects().empty()) return;
    auto* iris = *managers_->list.getObjects().begin();
    for (const flight::Carrier::Question& q : ship->ask(seconds, wheels)) {
        ig_interface::GeodeticHatHotRequest request;
        request.source.lat = q.at.lat;
        request.source.lon = q.at.lon;
        request.source.alt = q.at.alt;
        request.type = ig_interface::HatHotRequestType::hot;
        iris->requestHatHot(request, {&owner_, [ship, id = q.id](const sen::MethodResult<ig_interface::HatHotResponseBody>& answer) {
            const bool known = answer.isOk() && answer.getValue().valid && answer.getValue().hot;
            ship->learn(id, known ? std::optional<double>(answer.getValue().hot->get()) : std::nullopt);
        }});
    }
}

} // namespace talos
