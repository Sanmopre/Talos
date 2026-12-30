#include "contacts.h"

#include "convert.h"
#include "entity.h"

#include "sen/util/dr/dead_reckoner.h"

#include <algorithm>
#include <cmath>
#include <set>

namespace talos {

namespace {

// Reads an rpr.Platform by the names of its properties. One that comes from a recording has no C++ class.
class Platform {
public:
    explicit Platform(std::shared_ptr<sen::Object> object) : object_(std::move(object)) {}

    const sen::Object& asObject() const { return *object_; }
    rpr::SpatialVariantStruct getSpatial() const { return read<rpr::SpatialVariantStruct>(spatial_); }
    rpr::ForceIdentifierEnum8 getForceIdentifier() const { return read<rpr::ForceIdentifierEnum8>(force_); }
    rpr::EntityTypeStruct getEntityType() const { return read<rpr::EntityTypeStruct>(type_); }
    rpr::MarkingStruct getMarking() const { return read<rpr::MarkingStruct>(marking_); }
    rpr::EntityIdentifierStruct getEntityIdentifier() const { return read<rpr::EntityIdentifierStruct>(identifier_); }
    // Empty for a platform that is only of the RPR FOM.
    Id getId() const
    {
        const Id id = toId(read<netn::UuidArrayOfHLAbyte16>(uniqueId_));
        return id.size() == 16 && id != Id(16, '\0') ? id : Id {};
    }

private:
    const sen::Property* find(const char* name) const { return object_->getClass()->searchPropertyByName(name); }

    template <typename T>
    T read(const sen::Property* property) const
    {
        return property ? sen::toValue<T>(object_->getPropertyUntyped(property)) : T {};
    }

    std::shared_ptr<sen::Object> object_;
    const sen::Property* spatial_ = find("spatial");
    const sen::Property* force_ = find("forceIdentifier");
    const sen::Property* type_ = find("entityType");
    const sen::Property* marking_ = find("marking");
    const sen::Property* identifier_ = find("entityIdentifier");
    const sen::Property* uniqueId_ = find("uniqueId");
};

using Reckoner = sen::util::DeadReckoner<Platform>;

constexpr double kHandover = 0.5; // s that nobody may have an aircraft while it changes hands
constexpr double kClockError = 1; // s that the clock of another computer may be off before we stop trusting it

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
    ContactImpl(const std::string& source, const Program& program, const std::shared_ptr<sen::Object>& object)
        : ContactBase(object->getName()), platform_(object), reckoner_(platform_), kind_(kindOf(*object)), program_(program), id_(platform_.getId())
    {
        setNextKind(kind_);
        setNextSource(source);
    }
    ~ContactImpl() override = default;

    // Whether it has said where it is.
    bool update(sen::TimeStamp time)
    {
        // The time of a position is only worth something if both clocks agree. If not, take the time when it got here.
        auto config = reckoner_.getConfig();
        config.useCommitTimeAsOrigin = std::abs((time - platform_.asObject().getLastCommitTime()).toSeconds()) < kClockError;
        reckoner_.setConfig(config);
        now_ = reckoner_.geodeticSituation(time);

        const auto& at = now_.worldLocation;
        const auto& v = now_.velocityVector;
        const double sum = double(at.latitude) + double(at.longitude) + double(at.altitude) + double(v.x) + double(v.y) + double(v.z);
        // A platform without a position is at the centre of the earth.
        return std::isfinite(sum) && double(at.altitude) > -20000;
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
        return visitor;
    }

    const Id& id() const { return id_; }

    Foreign foreign() const
    {
        const flight::Visitor now = visitor();
        const auto& o = now_.orientation;
        const auto& w = now_.angularVelocity;
        const rpr::EntityTypeStruct t = platform_.getEntityType();
        Foreign f;
        f.name = getName();
        f.program = program_;
        f.identity = {id_, platform_.getEntityIdentifier()};
        f.type = {t.entityKind, t.domain, t.countryCode, t.category, t.subcategory, t.specific, t.extra};
        f.team = teamOf(platform_.getForceIdentifier());
        f.aircraft = kind_ == ContactKind::aircraft;
        f.moment = {now.position, now.velocity, double(o.psi), double(o.theta), double(o.phi), {double(w.x), double(w.y), double(w.z)}};
        for (double* n : {&f.moment.heading, &f.moment.pitch, &f.moment.roll, &f.moment.rates.x, &f.moment.rates.y, &f.moment.rates.z})
            if (!std::isfinite(*n)) *n = 0;
        f.acceleration = now.acceleration;
        f.time = now_.timeStamp;
        return f;
    }

    void showFederate(const std::string& name) { setNextFederate(name); }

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
    Program program_;
    Id id_;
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
    return std::any_of(contacts_.begin(), contacts_.end(), [&](const auto& c) { return c.second->shown && c.second->getName() == name; });
}

std::optional<Foreign> Contacts::find(const Id& id) const
{
    for (const auto& [object, contact] : contacts_)
        if (contact->shown && !id.empty() && contact->id() == id) return contact->foreign();
    return {};
}

std::optional<Foreign> Contacts::findNamed(const std::string& name) const
{
    for (const auto& [object, contact] : contacts_)
        if (contact->shown && !contact->id().empty() && contact->getName() == name) return contact->foreign();
    return {};
}

void Contacts::update(sen::kernel::KernelApi& api, sen::TimeStamp time, bool show, const std::function<std::string(const Foreign&)>& federateOf)
{
    std::set<const sen::Object*> here;
    for (const auto& object : platforms_->list.getUntypedObjects()) {
        if (dynamic_cast<const Entity*>(object.get())) continue; // one of our own
        here.insert(object.get());
        if (contacts_.count(object.get())) continue;
        const auto* owner = api.fetchOwnerInfo(object.get());
        contacts_[object.get()] = std::make_shared<ContactImpl>(owner ? owner->appName : api.getAppName(), programOf(api, *object), object);
    }
    for (auto it = contacts_.begin(); it != contacts_.end();) {
        if (here.count(it->first)) {
            ++it;
            continue;
        }
        if (it->second->shown) {
            bus_->remove(it->second);
            gone_.push_back({it->second->visitor(), time_, time_});
        }
        it = contacts_.erase(it);
    }

    visitors_.clear();
    for (const auto& [object, contact] : contacts_) {
        if (!contact->update(time)) continue;
        visitors_.push_back(contact->visitor());
        if (show || !contact->shown) {
            contact->show(visitors_.back());
            contact->showFederate(contact->id().empty() ? std::string() : federateOf(contact->foreign()));
        }
        if (!contact->shown) bus_->add(contact);
        contact->shown = true;
    }

    gone_.erase(std::remove_if(gone_.begin(), gone_.end(), [&](const Gone& g) { return has(g.visitor.name) || (time - g.since).toSeconds() > kHandover; }), gone_.end());
    for (auto& [visitor, since, at] : gone_) {
        visitor.position = flight::moved(visitor.position, visitor.velocity * (time - at).toSeconds());
        at = time;
        visitors_.push_back(visitor);
    }
    time_ = time;
}

} // namespace talos
