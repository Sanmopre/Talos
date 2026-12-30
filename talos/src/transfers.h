#pragma once

#include "contacts.h"
#include "federation.h"
#include "netn_tools.h"

#include "flight/fleet.h"

#include "sen/core/obj/native_object.h"

#include <list>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace talos {

// Where the aircraft are that come and go.
class Hangar {
public:
    virtual ~Hangar() = default;

    virtual std::string ours(const Id& id) const = 0; // the name, or empty
    virtual Id idOf(const std::string& name) const = 0; // of one of ours, or empty
    // Why this one cannot be given away now, or empty.
    virtual std::string held(const std::string& name) const = 0;
    // Takes it off the buses, where another program is about to publish it, and puts it back. It flies on meanwhile.
    virtual void hide(const std::string& name) = 0;
    virtual void show(const std::string& name) = 0;
    // It flies elsewhere now.
    virtual void forget(const std::string& name) = 0;

    // Makes an aircraft like this one, to go on with it as soon as the other program lets go. Throws why it cannot.
    virtual std::unique_ptr<flight::Aircraft> prepare(const Foreign& foreign) = 0;
    // Goes on with it from where it is by now.
    virtual Reply adopt(std::unique_ptr<flight::Aircraft> aircraft, const Foreign& foreign) = 0;

    virtual void say(const std::string& news) = 0;
    // Why nothing can come or go now, or empty.
    virtual std::string busy() const = 0;
};

// Hands aircraft over to other programs and takes over theirs, in the steps of NETN-TMR.
//
// HLA hands over the attributes of an object that stays. In sen an object belongs to the program that made it, so here the one who lets go
// removes its object, and the other one then publishes its own, with the same name and the same UUID.
class Transfers {
public:
    // The answers arrive in the thread of `owner`, which has to own this.
    Transfers(Federation& federation, sen::NativeObject& owner, Hangar& hangar, const Contacts& contacts);
    SEN_NOCOPY_NOMOVE(Transfers)

    Reply handOver(const std::string& name, const std::string& to);
    Reply takeOver(const std::string& contact);
    // Whom to ask for this platform, or empty if it cannot be taken over.
    std::string federateOf(const Foreign& foreign) const;

    // Right after the contacts, so that whoever leaves there comes here in the same moment.
    void update(double seconds);
    // Gives up everything that is under way.
    void stop();

private:
    enum class Stage { asked, moving, settling };
    struct Item {
        Id id;
        std::string name;
        std::optional<Foreign> from;               // as it was last seen, if it comes to us
        std::unique_ptr<flight::Aircraft> aircraft; // the one that waits to go on with it
        bool moved = false;
    };
    struct Deal {
        Id id;
        std::string with;
        bool byUs = false;   // we asked, so we tell how it ended
        bool giving = false;
        Stage stage = Stage::asked;
        std::vector<Item> items;
        double left = 0;     // s
        bool confirmed = false; // the other one says that it has them
    };

    std::vector<sen::ConnectionGuard> connect(federation::ParticipantInterface& other, const std::string& name);
    Reply ask(const Id& deal, const std::string& with, const std::vector<Id>& ids, bool giving);
    void answer(const Id& deal, const std::string& from, const netn::ArrayOfUuid& ids, const netn::AttributeNamesType& attributes, netn::TransferEnumType type);
    Deal* find(const Id& id, const std::string& with);
    void let(Deal& deal);   // go
    void undo(Deal& deal);
    // Goes on with a deal. Returns whether it is over.
    bool advance(Deal& deal);
    std::string prepare(Deal& deal, const std::vector<Id>& ids, netn::NoOfferReasonEnumType& reason);
    static std::string names(const Deal& deal);

    Federation& federation_;
    sen::NativeObject& owner_;
    Hangar& hangar_;
    const Contacts& contacts_;
    std::list<Deal> deals_;
};

} // namespace talos
