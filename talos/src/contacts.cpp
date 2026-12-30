#include "contacts.h"

#include "convert.h"
#include "entity.h"
#include "platform.h"

#include <algorithm>
#include <cmath>
#include <set>

namespace talos {

namespace {

ContactKind kindOf(const sen::Object& platform)
{
    static const std::pair<const char*, ContactKind> kinds[] = {
        {"rpr.Aircraft", ContactKind::aircraft},
        {"rpr.GroundVehicle", ContactKind::groundVehicle},
        {"rpr.AmphibiousVehicle", ContactKind::amphibiousVehicle},
        {"rpr.SurfaceVessel", ContactKind::surfaceVessel},
        {"rpr.SubmersibleVessel", ContactKind::submersibleVessel},
        {"rpr.Spacecraft", ContactKind::spacecraft},
        {"rpr.MultiDomainPlatform", ContactKind::multiDomainPlatform},
    };
    for (const auto& [name, kind] : kinds)
        if (platform.getClass()->isSameOrInheritsFrom(std::string(name))) return kind;
    return ContactKind::other;
}

bool onSurface(ContactKind kind)
{
    return kind == ContactKind::groundVehicle || kind == ContactKind::amphibiousVehicle || kind == ContactKind::surfaceVessel ||
           kind == ContactKind::submersibleVessel;
}

// How large it looks to a radar, in m2: round numbers.
double sizeOf(ContactKind kind)
{
    switch (kind) {
    case ContactKind::surfaceVessel: return 5000;
    case ContactKind::groundVehicle:
    case ContactKind::amphibiousVehicle: return 20;
    case ContactKind::submersibleVessel: return 1;
    default: return 5;
    }
}

// The FOM has several friendly, opposing and neutral sides. They come in turns: 1 friendly, 2 opposing, 3 neutral, 4 friendly...
Team teamOf(rpr::ForceIdentifierEnum8 force)
{
    const auto n = static_cast<unsigned>(force);
    if (n == 0) return Team::neutral;
    return n % 3 == 1 ? Team::blue : n % 3 == 2 ? Team::red : Team::neutral;
}

std::string textOf(const rpr::EntityTypeStruct& t)
{
    std::string text = std::to_string(t.entityKind);
    for (const unsigned n : {unsigned(t.domain), unsigned(t.countryCode), unsigned(t.category), unsigned(t.subcategory),
                             unsigned(t.specific), unsigned(t.extra)})
        text += "." + std::to_string(n);
    return text;
}

std::string textOf(const rpr::MarkingStruct& marking)
{
    std::string text;
    if (marking.markingEncodingType != rpr::MarkingEncodingEnum8::ascii) return text;
    for (const auto c : marking.markingData) {
        if (c == 0) break;
        if (c >= 32 && c < 127) text += static_cast<char>(c);
    }
    return text;
}

} // namespace

class ContactImpl final : public ContactBase {
    SEN_NOCOPY_NOMOVE(ContactImpl)

public:
    ContactImpl(const std::string& source, const std::shared_ptr<sen::Object>& object)
        : ContactBase(object->getName()), platform_(object), reckoner_(platform_), kind_(kindOf(*object))
    {
        setNextKind(kind_);
        setNextSource(source);
    }
    ~ContactImpl() override = default;

    // Whether it has said where it is.
    bool update(sen::TimeStamp time)
    {
        now_ = situationOf(reckoner_, platform_, time);
        return isSomewhere(now_);
    }

    flight::Visitor visitor() const
    {
        const auto& at = now_.worldLocation;
        flight::Visitor visitor;
        visitor.name = getName();
        visitor.position = {double(at.latitude), double(at.longitude), double(at.altitude)};
        if (!now_.isFrozen) {
            const auto &v = now_.velocityVector;
            const auto &a = now_.accelerationVector;
            visitor.velocity = {double(v.x), double(v.y), double(v.z)};
            const flight::Vec3 acceleration {double(a.x), double(a.y), double(a.z)};
            if (std::isfinite(norm(acceleration))) visitor.acceleration = acceleration;
        }
        visitor.surface = onSurface(kind_);
        visitor.team = static_cast<int>(teamOf(platform_.getForceIdentifier()));
        if (std::isfinite(double(now_.orientation.psi))) visitor.heading = double(now_.orientation.psi);
        visitor.size = sizeOf(kind_);
        return visitor;
    }

    void show(const flight::Visitor& visitor)
    {
        const auto& o = now_.orientation;
        ContactTrack track;
        track.latitudeDeg = visitor.position.lat;
        track.longitudeDeg = visitor.position.lon;
        track.altitudeFt = visitor.position.alt / flight::kFoot;
        if (std::isfinite(double(o.psi) + double(o.theta) + double(o.phi))) {
            track.headingDeg = toBearing(double(o.psi));
            track.pitchDeg = toDegrees(double(o.theta));
            track.rollDeg = toDegrees(double(o.phi));
        }
        track.speedKt = std::hypot(visitor.velocity.x, visitor.velocity.y) / flight::kKnot;
        track.verticalFpm = -visitor.velocity.z / flight::kFoot * 60;
        setNextTrack(track);
        setNextTeam(teamOf(platform_.getForceIdentifier()));
        setNextEntityType(textOf(platform_.getEntityType()));
        setNextMarking(textOf(platform_.getMarking()));
    }

    bool shown = false;

private:
    Platform platform_;
    Reckoner reckoner_;
    ContactKind kind_;
    sen::util::GeodeticSituation now_;
};

Contacts::Contacts(sen::kernel::KernelApi& api, const std::string& platformBus, const std::string& contactBus)
    : bus_(api.getSource(contactBus)),
      platforms_(api.selectFrom<sen::Object>(platformBus, "SELECT rpr.Platform FROM " + platformBus))
{
}

Contacts::~Contacts() = default;

bool Contacts::has(const std::string& name) const
{
    return std::any_of(visitors_.begin(), visitors_.end(), [&](const flight::Visitor& v) { return v.name == name; });
}

void Contacts::update(sen::kernel::KernelApi& api, sen::TimeStamp time, bool show)
{
    std::set<const sen::Object*> here;
    for (const auto& object : platforms_->list.getUntypedObjects()) {
        if (dynamic_cast<const Entity*>(object.get())) continue; // one of our own
        here.insert(object.get());
        if (contacts_.count(object.get())) continue;
        const auto* owner = api.fetchOwnerInfo(object.get());
        contacts_[object.get()] = std::make_shared<ContactImpl>(owner ? owner->appName : api.getAppName(), object);
    }
    for (auto it = contacts_.begin(); it != contacts_.end();) {
        if (here.count(it->first)) {
            ++it;
            continue;
        }
        if (it->second->shown) bus_->remove(it->second);
        it = contacts_.erase(it);
    }

    visitors_.clear();
    for (const auto& [object, contact] : contacts_) {
        if (!contact->update(time)) continue;
        visitors_.push_back(contact->visitor());
        if (show || !contact->shown) contact->show(visitors_.back());
        if (!contact->shown) bus_->add(contact);
        contact->shown = true;
    }
}

} // namespace talos
