#include "stl/guests/guests.stl.h"

#include "federation/federation.xml.h"
#include "netn/netn-physical.xml.h"

#include "sen/kernel/component_api.h"
#include "sen/util/dr/dead_reckoner.h"
#include "sen/util/dr/settable_dead_reckoner.h"

#include <cmath>
#include <map>
#include <memory>
#include <optional>
#include <stdexcept>
#include <vector>

namespace guests {

namespace {

constexpr double kRad = 3.14159265358979323846 / 180, kFoot = 0.3048, kKnot = 1852.0 / 3600, kEarth = 6371000;

using Bytes = std::vector<std::uint8_t>;

template <typename To, typename From>
To copy(const From& from)
{
    To to;
    for (const auto b : from) to.push_back(b);
    return to;
}

std::string hexOf(const Bytes& bytes)
{
    std::string text;
    for (const auto b : bytes) text += "0123456789abcdef"[b >> 4], text += "0123456789abcdef"[b & 15];
    return text;
}
Bytes bytesOf(const std::string& hex)
{
    Bytes bytes;
    for (std::size_t i = 0; i + 1 < hex.size(); i += 2) bytes.push_back(static_cast<std::uint8_t>(std::stoi(hex.substr(i, 2), nullptr, 16)));
    return bytes;
}

rpr::WorldLocationStruct locationOf(const Point& p)
{
    const double a = 6378137, e2 = 0.00669437999014, lat = p.latitudeDeg * kRad, lon = p.longitudeDeg * kRad;
    const double n = a / std::sqrt(1 - e2 * std::sin(lat) * std::sin(lat)), out = (n + p.altitudeM) * std::cos(lat);
    rpr::WorldLocationStruct location;
    location.x = out * std::cos(lon), location.y = out * std::sin(lon), location.z = (n * (1 - e2) + p.altitudeM) * std::sin(lat);
    return location;
}

class Us final : public federation::ParticipantBase<> {
    SEN_NOCOPY_NOMOVE(Us)

public:
    using ParticipantBase::ParticipantBase;
    ~Us() override = default;
};

// Flies straight on from where it is.
class Flying final : public netn::NETNAircraftBase<> {
    SEN_NOCOPY_NOMOVE(Flying)

public:
    Flying(const std::string& name, const rpr::EntityTypeStruct& type, const rpr::EntityIdentifierStruct& number, const Bytes& id, const sen::util::GeodeticSituation& at)
        : NETNAircraftBase(name, type, number, type, copy<netn::UuidArrayOfHLAbyte16>(id), name), at_(at), spatial_(*this, {0.5, 0.05f, sen::util::ReferenceSystem::world})
    {
        setNextForceIdentifier(static_cast<rpr::ForceIdentifierEnum8>(2));
        at_.angularVelocity = {};
        at_.accelerationVector = {};
    }
    ~Flying() override = default;

    void move(sen::TimeStamp time)
    {
        const double dt = (time - at_.timeStamp).toSeconds();
        const double lat = double(at_.worldLocation.latitude) + double(at_.velocityVector.x) * dt / kEarth / kRad;
        const double lon = double(at_.worldLocation.longitude) + double(at_.velocityVector.y) * dt / kEarth / kRad / std::cos(lat * kRad);
        at_.worldLocation = {lat, lon, double(at_.worldLocation.altitude) - double(at_.velocityVector.z) * dt};
        at_.timeStamp = time;
        spatial_.setSpatial(at_);
    }

private:
    sen::util::GeodeticSituation at_;
    sen::util::SettableDeadReckoner<rpr::BaseEntityBase<>> spatial_;
};

} // namespace

class AllyImpl final : public AllyBase {
    SEN_NOCOPY_NOMOVE(AllyImpl)

public:
    using AllyBase::AllyBase;
    ~AllyImpl() override = default;

    void registered(sen::kernel::RegistrationApi& api) override
    {
        entities_ = api.getSource(getEntityBus());
        federation_ = api.getSource(getFederationBus());
        us_ = std::make_shared<Us>(getFederateName());
        federation_->add(us_);
        platforms_ = api.selectAllFrom<netn::NETNAircraftInterface>(getEntityBus());
        others_ = api.selectAllFrom<federation::ParticipantInterface>(getFederationBus());
    }

    void update(sen::kernel::RunApi& api) override
    {
        const sen::TimeStamp now = api.getTime();
        if (time_ == sen::TimeStamp {}) begin(now);
        time_ = now;
        for (const auto* other : others_->list.getObjects())
            if (other->asObject().getName() != getFederateName() && !connections_.count(other)) connect(const_cast<federation::ParticipantInterface&>(*other));

        // Whoever lets go of one may say so in the moment when it is gone already.
        for (const auto* p : platforms_->list.getObjects())
            known_[copy<Bytes>(p->getUniqueId())] = {p->asObject().getName(), p->getEntityType(), p->getEntityIdentifier(),
                                                     sen::util::DeadReckoner<netn::NETNAircraftInterface>(*p).geodeticSituation(now)};

        std::string flown;
        for (const auto& [name, aircraft] : flown_) {
            aircraft->move(now);
            flown += (flown.empty() ? "" : ",") + name;
        }
        setNextFlown(flown);

        // Takes over whom the other one has let go.
        for (auto it = coming_.begin(); it != coming_.end();) {
            const Known& known = known_.at(it->id);
            if (find(known.name)) {
                ++it;
                continue;
            }
            auto aircraft = std::make_shared<Flying>(known.name, known.type, known.number, it->id, known.at);
            aircraft->move(now);
            entities_->add(aircraft);
            flown_[known.name] = aircraft;
            if (it->asked) us_->transferResult(copy<netn::TransactionId>(it->deal), true);
            it = coming_.erase(it);
        }
    }

protected:
    std::string giveImpl(const Order& o) override
    {
        const Bytes id = fresh();
        const auto task = copy<netn::TransactionId>(id);
        const auto taskee = copy<netn::UUID>(idOf(o.taskee)), whom = copy<netn::UUID>(idOf(o.whom));
        const hla::MaybeString by = std::string("chief"), why;
        netn::Datetime18 when;
        for (const char c : o.when) when.push_back(static_cast<std::decay_t<decltype(when.front())>>(c));
        const auto mode = o.concurrent ? netn::TaskModeEnum8::concurrentMode : netn::TaskModeEnum8::nonConcurrentMode;
        netn::ArrayOfWorldLocationStruct path;
        for (const Point& p : o.points) path.push_back(locationOf(p));
        const f32 value = static_cast<f32>(o.value);
        const auto patrol = static_cast<netn::PatrolTypeEnum32>(o.type);
        if (o.kind == "TurnToHeading") us_->turnToHeading(task, taskee, by, when, why, mode, {}, value);
        else if (o.kind == "Move") us_->move(task, taskee, by, when, why, mode, {}, value, o.seconds);
        else if (o.kind == "SetOrderedAltitude") us_->setOrderedAltitude(task, taskee, by, when, why, mode, {}, o.value, static_cast<netn::AltitudeTypeEnum8>(o.type));
        else if (o.kind == "SetOrderedSpeed") us_->setOrderedSpeed(task, taskee, by, when, why, mode, {}, value);
        else if (o.kind == "FollowEntity") us_->followEntity(task, taskee, by, when, why, mode, {}, whom, 100.0f, 60.0f, 0.0f, o.seconds);
        else if (o.kind == "MoveToEntity") us_->moveToEntity(task, taskee, by, when, why, mode, {}, whom, {}, {}, {});
        else if (o.kind == "MoveToLocation") us_->moveToLocation(task, taskee, by, when, why, mode, {}, path.back(), {}, {}, {}, {});
        else if (o.kind == "Patrol") us_->patrol(task, taskee, by, when, why, mode, {}, path, patrol, {}, {});
        else if (o.kind == "PatrolRepeating") us_->patrolRepeating(task, taskee, by, when, why, mode, {}, path, patrol, {}, {}, o.seconds, o.interval);
        else if (o.kind == "Wait") us_->wait(task, taskee, by, when, why, mode, {}, o.seconds);
        else if (o.kind == "FireAtEntity") us_->fireAtEntity(task, taskee, by, when, why, mode, {}, whom);
        else if (o.kind == "EstablishCheckPoint") us_->establishCheckPoint(task, taskee, by, when, why, mode, {}, "gate", path.back(), whom, o.seconds, {});
        else if (o.kind == "Observe") {
            netn::GeodeticCircle circle;
            circle.centerPoint = {o.points.front().latitudeDeg, o.points.front().longitudeDeg};
            circle.radius = value;
            us_->observe(task, taskee, by, when, why, mode, {}, circle);
        } else throw std::runtime_error("no such order");
        return hexOf(id);
    }

    void cancelImpl(const std::string& taskee, const std::string& orders) override
    {
        const auto id = copy<netn::TransactionId>(fresh());
        const auto who = copy<netn::UUID>(idOf(taskee));
        if (orders.empty()) return us_->cancelAllTasks(id, who, {}, {});
        netn::ArrayOfTaskIds tasks;
        tasks.push_back(copy<std::decay_t<decltype(tasks.front())>>(bytesOf(orders)));
        us_->cancelSpecifiedTasks(id, who, {}, {}, tasks);
    }

    void askCapabilitiesImpl(const std::string& taskee) override { us_->querySupportedCapabilities(copy<netn::TransactionId>(fresh()), copy<netn::UUID>(idOf(taskee)), {}); }

    void behaveImpl(const std::string& how) override { how_ = how; }

    void requestImpl(const std::string& from, const std::string& name, bool acquire) override
    {
        const Bytes deal = fresh();
        asked_[deal] = {idOf(name), name, acquire};
        setNextResult("");
        us_->requestTransfer(copy<netn::TransactionId>(deal), from, listOf(name), {}, acquire ? netn::TransferEnumType::acquire : netn::TransferEnumType::divest);
    }

    void initiateImpl(const std::string& asks, const std::string& answers, const std::string& name, bool acquire) override
    {
        us_->initiateTransfer(copy<netn::TransactionId>(fresh()), asks, answers, listOf(name), {}, acquire ? netn::TransferEnumType::acquire : netn::TransferEnumType::divest);
    }

private:
    struct Known {
        std::string name;
        rpr::EntityTypeStruct type;
        rpr::EntityIdentifierStruct number;
        sen::util::GeodeticSituation at;
    };
    struct Coming {
        Bytes deal, id;
        bool asked;
    };
    struct Asked {
        Bytes id;
        std::string name;
        bool acquire;
    };

    void begin(sen::TimeStamp now)
    {
        const Guest& g = getAircraft();
        sen::util::GeodeticSituation at;
        at.timeStamp = now;
        at.worldLocation = {g.latitudeDeg, g.longitudeDeg, g.altitudeFt * kFoot};
        const double h = g.headingDeg * kRad, v = g.speedKt * kKnot;
        at.orientation = {static_cast<f32>(h), 0.0f, 0.0f};
        at.velocityVector = {static_cast<f32>(v * std::cos(h)), static_cast<f32>(v * std::sin(h)), 0.0f};
        // An F-16.
        rpr::EntityTypeStruct type;
        type.entityKind = 1, type.domain = 2, type.countryCode = 225, type.category = 1, type.subcategory = 3;
        rpr::EntityIdentifierStruct number;
        number.federateIdentifier.siteID = 3, number.federateIdentifier.applicationID = 1, number.entityNumber = 77;
        flown_[g.name] = std::make_shared<Flying>(g.name, type, number, fresh(), at);
        flown_[g.name]->move(now);
        entities_->add(flown_[g.name]);
    }

    const netn::NETNAircraftInterface* find(const std::string& name) const
    {
        for (const auto* p : platforms_->list.getObjects())
            if (p->asObject().getName() == name) return p;
        return nullptr;
    }

    // One that nobody has, for a name that nobody has.
    Bytes idOf(const std::string& name)
    {
        const auto* platform = find(name);
        return platform ? copy<Bytes>(platform->getUniqueId()) : fresh();
    }

    Bytes fresh()
    {
        Bytes id(16, 0xa1);
        ++count_;
        id[14] = static_cast<std::uint8_t>(count_ >> 8), id[15] = static_cast<std::uint8_t>(count_);
        return id;
    }

    netn::ArrayOfUuid listOf(const std::string& name)
    {
        netn::ArrayOfUuid list;
        list.push_back(copy<netn::UuidArrayOfHLAbyte16>(idOf(name)));
        return list;
    }

    void take(const Bytes& deal, const Bytes& id, bool asked)
    {
        if (known_.count(id)) coming_.push_back({deal, id, asked});
    }

    void letGo(const std::string& name)
    {
        const auto it = flown_.find(name);
        if (it == flown_.end()) return;
        entities_->remove(it->second);
        flown_.erase(it);
    }

    void connect(federation::ParticipantInterface& other)
    {
        auto& all = connections_[&other];
        all.push_back(other.onRequestTransfer({this, [this](const netn::TransactionId& deal, const std::string& answers, const netn::ArrayOfUuid& ids, const netn::AttributeNamesType&, const netn::TransferEnumType& type) {
            if (answers != getFederateName() || how_ == "silent") return;
            if (how_ == "refuse") return us_->offerTransfer(deal, false, netn::NoOfferReasonEnumType::federateTooBusy);
            us_->offerTransfer(deal, true, {});
            if (how_ == "lose") return;
            for (const auto& id : ids) {
                if (type == netn::TransferEnumType::divest) take(copy<Bytes>(deal), copy<Bytes>(id), false);
                else
                    for (const auto& [name, aircraft] : std::map(flown_))
                        if (copy<Bytes>(aircraft->getUniqueId()) == copy<Bytes>(id)) letGo(name);
            }
        }}));
        all.push_back(other.onOfferTransfer({this, [this](const netn::TransactionId& deal, bool offering, const netn::MaybeNoOfferReasonEnumType&) {
            const auto it = asked_.find(copy<Bytes>(deal));
            if (it == asked_.end()) return;
            setNextResult(offering ? "offered" : "refused");
            if (offering && how_ != "lose") {
                if (it->second.acquire) take(it->first, it->second.id, true);
                else letGo(it->second.name);
            }
            asked_.erase(it);
        }}));
    }

    std::shared_ptr<sen::ObjectSource> entities_, federation_;
    std::shared_ptr<Us> us_;
    std::shared_ptr<sen::Subscription<netn::NETNAircraftInterface>> platforms_;
    std::shared_ptr<sen::Subscription<federation::ParticipantInterface>> others_;
    std::map<const federation::ParticipantInterface*, std::vector<sen::ConnectionGuard>> connections_;
    std::map<std::string, std::shared_ptr<Flying>> flown_;
    std::map<Bytes, Known> known_;
    std::map<Bytes, Asked> asked_;
    std::vector<Coming> coming_;
    std::string how_ = "well";
    sen::TimeStamp time_;
    unsigned count_ = 0;
};

SEN_EXPORT_CLASS(AllyImpl)

} // namespace guests
