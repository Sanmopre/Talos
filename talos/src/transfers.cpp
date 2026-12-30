#include "transfers.h"

#include <algorithm>
#include <cctype>
#include <set>
#include <stdexcept>
#include <utility>

namespace talos {

using netn::NoOfferReasonEnumType;
using netn::TransferEnumType;

namespace {

constexpr double kAnswer = 10; // s to wait for an answer
constexpr double kMove = 5;    // s for the other program to let go, or to go on

// The attributes of an aircraft, as the FOM writes them.
std::set<std::string> attributes()
{
    std::set<std::string> names;
    for (const auto& property : netn::NETNAircraftInterface::meta()->getProperties(sen::ClassType::SearchMode::includeParents)) {
        std::string name(property->getName());
        name[0] = static_cast<char>(std::toupper(static_cast<unsigned char>(name[0])));
        names.insert(name);
    }
    return names;
}

std::string toText(NoOfferReasonEnumType reason)
{
    switch (reason) {
    case NoOfferReasonEnumType::capabilityDoesNotMatch: return "it cannot fly that";
    case NoOfferReasonEnumType::attributeSetTooRestricted: return "it wants more than was offered";
    case NoOfferReasonEnumType::attributeSetTooExtensive: return "it does not give all of it";
    case NoOfferReasonEnumType::federateTooBusy: return "it is busy";
    case NoOfferReasonEnumType::attributeSetNotCompatibleWithPublication: return "it does not publish that";
    case NoOfferReasonEnumType::ownershipStateNotCompatibleWithRequest: return "it is not the owner";
    case NoOfferReasonEnumType::entityNotKnown: return "it does not know that aircraft";
    default: return "it gives no reason";
    }
}

} // namespace

Transfers::Transfers(Federation& federation, sen::NativeObject& owner, Hangar& hangar, const Contacts& contacts)
    : federation_(federation), owner_(owner), hangar_(hangar), contacts_(contacts)
{
    federation_.listen([this](federation::ParticipantInterface& other, const std::string& name) { return connect(other, name); });
}

std::vector<sen::ConnectionGuard> Transfers::connect(federation::ParticipantInterface& other, const std::string& name)
{
    std::vector<sen::ConnectionGuard> connections;
    // Somebody else has us ask for a handover.
    connections.push_back(other.onInitiateTransfer({&owner_, [this](const netn::TransactionId& id, const std::string& asks, const std::string& answers, const netn::ArrayOfUuid& instances,
                                                                    const netn::AttributeNamesType&, const TransferEnumType& type) {
        if (asks != federation_.name()) return;
        std::vector<Id> ids;
        for (const auto& instance : instances) ids.push_back(toId(instance));
        Reply reply {false, "nothing in sen is without an owner, so there is nothing to acquire without asking"};
        if (type == TransferEnumType::acquire || type == TransferEnumType::divest) reply = ask(toId(id), answers, ids, type == TransferEnumType::divest);
        if (reply.accepted) return;
        hangar_.say("no handover: " + reply.message);
        federation_.us().transferResult(id, false);
    }}));
    connections.push_back(other.onRequestTransfer({&owner_, [this, name](const netn::TransactionId& id, const std::string& answers, const netn::ArrayOfUuid& instances,
                                                                         const netn::AttributeNamesType& wanted, const TransferEnumType& type) {
        if (answers == federation_.name()) answer(toId(id), name, instances, wanted, type);
    }}));
    connections.push_back(other.onOfferTransfer({&owner_, [this, name](const netn::TransactionId& id, bool offering, const netn::MaybeNoOfferReasonEnumType& reason) {
        Deal* deal = find(toId(id), name);
        if (!deal || !deal->byUs || deal->stage != Stage::asked) return;
        if (offering) return let(*deal);
        hangar_.say(name + (deal->giving ? " does not take " : " does not give ") + names(*deal) + ": " + toText(reason ? *reason : NoOfferReasonEnumType::other));
        deals_.remove_if([&](const Deal& d) { return &d == deal; });
    }}));
    connections.push_back(other.onCancelRequest({&owner_, [this, name](const netn::TransactionId& id, const netn::MaybeCancellationReasonEnum32&) {
        Deal* deal = find(toId(id), name);
        if (!deal || deal->byUs) return;
        undo(*deal);
        hangar_.say(name + " has called off the handover of " + names(*deal));
        deals_.remove_if([&](const Deal& d) { return &d == deal; });
    }}));
    connections.push_back(other.onTransferResult({&owner_, [this, name](const netn::TransactionId& id, bool completed) {
        Deal* deal = find(toId(id), name);
        if (!deal || deal->byUs) return;
        // They are gone from here as soon as they are seen there.
        if (completed && deal->giving) {
            deal->confirmed = true;
            return;
        }
        if (!completed) {
            undo(*deal);
            hangar_.say("the handover of " + names(*deal) + " with " + name + " has failed");
        }
        if (!completed || deal->stage == Stage::settling) deals_.remove_if([&](const Deal& d) { return &d == deal; });
        else deal->confirmed = true;
    }}));
    return connections;
}

Transfers::Deal* Transfers::find(const Id& id, const std::string& with)
{
    const auto it = std::find_if(deals_.begin(), deals_.end(), [&](const Deal& d) { return d.id == id && d.with == with; });
    return it == deals_.end() ? nullptr : &*it;
}

std::string Transfers::names(const Deal& deal)
{
    std::string text;
    for (const Item& item : deal.items) text += (text.empty() ? "" : ", ") + item.name;
    return text;
}

std::string Transfers::federateOf(const Foreign& foreign) const
{
    return foreign.aircraft ? federation_.in(foreign.program) : std::string();
}

// ---------------------------------------------------------------------------------------------------- asking and answering

// Fills in the aircraft of a deal. Returns why it cannot be, or nothing.
std::string Transfers::prepare(Deal& deal, const std::vector<Id>& ids, NoOfferReasonEnumType& reason)
{
    reason = NoOfferReasonEnumType::federateTooBusy;
    if (std::string busy = hangar_.busy(); !busy.empty()) return busy;
    reason = NoOfferReasonEnumType::entityNotKnown;
    if (ids.empty()) return "no aircraft was named";
    for (const Id& id : ids) {
        // Whoever asks for it again has heard that it went well.
        deals_.remove_if([&](const Deal& d) { return d.stage == Stage::settling && std::any_of(d.items.begin(), d.items.end(), [&](const Item& i) { return i.id == id; }); });
        for (const Deal& other : deals_)
            for (const Item& item : other.items)
                if (item.id == id) return reason = NoOfferReasonEnumType::federateTooBusy, item.name + " is being handed over already";
        Item item;
        item.id = id;
        if (deal.giving) {
            item.name = hangar_.ours(id);
            if (item.name.empty()) return "an aircraft with the UUID " + talos::toText(id) + " is not here";
            if (std::string held = hangar_.held(item.name); !held.empty()) return reason = NoOfferReasonEnumType::other, held;
        } else {
            item.from = contacts_.find(id);
            if (!item.from) return "nobody has seen an aircraft with the UUID " + talos::toText(id);
            item.name = item.from->name;
            if (federateOf(*item.from) != deal.with) return reason = NoOfferReasonEnumType::ownershipStateNotCompatibleWithRequest, item.name + " does not belong to " + deal.with;
            try {
                item.aircraft = hangar_.prepare(*item.from);
            } catch (const std::exception& e) {
                return reason = NoOfferReasonEnumType::capabilityDoesNotMatch, e.what();
            }
        }
        deal.items.push_back(std::move(item));
    }
    return {};
}

Reply Transfers::ask(const Id& id, const std::string& with, const std::vector<Id>& ids, bool giving)
{
    if (!federation_.has(with)) return {false, "there is no program called " + with};
    Deal deal;
    deal.id = id, deal.with = with, deal.byUs = true, deal.giving = giving, deal.left = kAnswer;
    NoOfferReasonEnumType reason {};
    if (const std::string wrong = prepare(deal, ids, reason); !wrong.empty()) return {false, wrong};
    netn::ArrayOfUuid instances;
    for (const Id& one : ids) instances.push_back(idAs<netn::UuidArrayOfHLAbyte16>(one));
    netn::AttributeNamesType all;
    for (const std::string& name : attributes()) all.push_back(name);
    federation_.us().requestTransfer(idAs<netn::TransactionId>(id), with, instances, all, giving ? TransferEnumType::divest : TransferEnumType::acquire);
    deals_.push_back(std::move(deal));
    return {true, "asking " + with};
}

Reply Transfers::handOver(const std::string& name, const std::string& to)
{
    const Id id = hangar_.idOf(name);
    if (id.empty()) return {false, "there is no aircraft called " + name};
    return ask(makeId(), to, {id}, true);
}

Reply Transfers::takeOver(const std::string& contact)
{
    const std::optional<Foreign> foreign = contacts_.findNamed(contact);
    const std::string owner = foreign ? federateOf(*foreign) : std::string();
    if (owner.empty()) return {false, contact + " cannot be taken over: its program does not know how to hand it over"};
    return ask(makeId(), owner, {foreign->identity.id}, false);
}

void Transfers::answer(const Id& id, const std::string& from, const netn::ArrayOfUuid& instances, const netn::AttributeNamesType& wanted, TransferEnumType type)
{
    Deal deal;
    deal.id = id, deal.with = from, deal.giving = type == TransferEnumType::acquire;
    const auto refuse = [&](NoOfferReasonEnumType reason, const std::string& why) {
        federation_.us().offerTransfer(idAs<netn::TransactionId>(id), false, reason);
        hangar_.say("no handover with " + from + ": " + why);
    };
    if (type != TransferEnumType::acquire && type != TransferEnumType::divest) return refuse(NoOfferReasonEnumType::other, "it neither gives nor takes");
    // An aircraft comes and goes as a whole here. Whoever names some attributes has to name at least where it is.
    if (!wanted.empty()) {
        const std::set<std::string> known = attributes();
        for (const std::string& name : wanted)
            if (!known.count(name)) return refuse(NoOfferReasonEnumType::attributeSetNotCompatibleWithPublication, "aircraft have no attribute " + name);
        if (std::find(wanted.begin(), wanted.end(), "Spatial") == wanted.end())
            return refuse(NoOfferReasonEnumType::attributeSetTooRestricted, "an aircraft can only be handed over as a whole");
    }
    std::vector<Id> ids;
    for (const auto& instance : instances) ids.push_back(toId(instance));
    NoOfferReasonEnumType reason {};
    if (const std::string wrong = prepare(deal, ids, reason); !wrong.empty()) return refuse(reason, wrong);
    federation_.us().offerTransfer(idAs<netn::TransactionId>(id), true, {});
    deals_.push_back(std::move(deal));
    let(deals_.back());
}

// ---------------------------------------------------------------------------------------------------- moving

void Transfers::let(Deal& deal)
{
    deal.stage = Stage::moving;
    deal.left = kMove;
    if (!deal.giving) return;
    for (const Item& item : deal.items) hangar_.hide(item.name);
}

void Transfers::undo(Deal& deal)
{
    if (deal.stage == Stage::asked) return;
    for (Item& item : deal.items) {
        if (deal.giving && !item.moved) hangar_.show(item.name);
        if (!deal.giving && item.moved) hangar_.forget(item.name);
    }
}

bool Transfers::advance(Deal& deal)
{
    const auto done = [&] { return std::all_of(deal.items.begin(), deal.items.end(), [](const Item& i) { return i.moved; }); };
    const auto conclude = [&](bool completed) {
        if (deal.byUs) federation_.us().transferResult(idAs<netn::TransactionId>(deal.id), completed);
    };
    const bool late = deal.left <= 0 || !hangar_.busy().empty();

    if (deal.stage == Stage::asked) {
        // The word that it goes may come after it has gone.
        for (Item& item : deal.items)
            if (auto seen = deal.giving ? std::nullopt : contacts_.find(item.id)) item.from = std::move(seen);
        if (!late && federation_.has(deal.with)) return false;
        federation_.us().cancelRequest(idAs<netn::TransactionId>(deal.id), late ? netn::CancellationReasonEnum32::timeOut : netn::CancellationReasonEnum32::other);
        hangar_.say(deal.with + " does not answer about " + names(deal));
        return true;
    }
    if (deal.stage == Stage::settling) return late || deal.confirmed;

    for (Item& item : deal.items) {
        if (item.moved) continue;
        if (deal.giving) {
            if (hangar_.ours(item.id).empty()) return undo(deal), conclude(false), hangar_.say(item.name + " was lost before " + deal.with + " had it"), true; // crashed meanwhile
            if (!contacts_.find(item.id)) continue;
            hangar_.forget(item.name);
            item.moved = true;
        } else if (auto seen = contacts_.find(item.id)) {
            item.from = std::move(seen);
        } else {
            const Reply reply = hangar_.adopt(std::move(item.aircraft), *item.from);
            if (!reply.accepted) return undo(deal), conclude(false), hangar_.say("the handover of " + item.name + " has failed: " + reply.message), true;
            item.moved = true;
        }
    }
    if (done()) {
        conclude(true);
        hangar_.say(names(deal) + (deal.giving ? " now flies with " + deal.with : " now flies here, from " + deal.with));
        if (deal.byUs || deal.giving || deal.confirmed) return true;
        // The other one may still find that it has gone wrong.
        deal.stage = Stage::settling;
        deal.left = kMove;
        return false;
    }
    if (!late) return false;
    // Somebody who says that it has them, but does not show them, has them all the same.
    if (deal.giving && deal.confirmed) {
        for (const Item& item : deal.items)
            if (!item.moved) hangar_.forget(item.name);
        return true;
    }
    undo(deal);
    conclude(false);
    hangar_.say("the handover of " + names(deal) + " with " + deal.with + " has failed" + (deal.giving ? ", it flies on here" : ""));
    return true;
}

void Transfers::update(double seconds)
{
    for (auto it = deals_.begin(); it != deals_.end();) {
        it->left -= seconds;
        it = advance(*it) ? deals_.erase(it) : std::next(it);
    }
}

void Transfers::stop()
{
    for (Deal& deal : deals_) deal.left = 0;
    update(0);
}

} // namespace talos
