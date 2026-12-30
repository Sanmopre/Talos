#pragma once

#include "federation.h"
#include "netn_tools.h"
#include "smart_aircraft.h"

#include "flight/fleet.h"

#include "sen/core/obj/native_object.h"

#include <deque>
#include <functional>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <vector>

namespace talos {

// One of our aircraft: who takes its orders, and what flies.
struct Taskee {
    SmartAircraftImpl* orders;
    flight::Aircraft* flying;
};

// Orders of other programs to our aircraft in the words of NETN-ETR, and the reports about them. Each order goes to the same pilot as
// those of the page, who flies it, or says why not.
class Tasking {
public:
    // What it has to know of the fleet.
    struct World {
        std::function<std::optional<Taskee>(const Id&)> find;       // one of ours
        std::function<std::vector<Taskee>()> all;
        std::function<std::string(const Id&)> nameOf;               // anybody with a UUID, or empty
        std::function<std::optional<flight::GeoPoint>(const std::string&)> where; // anybody
        std::function<double(const flight::GeoPoint&)> ground;      // m above sea level
        std::function<double()> now;                                // the time in the simulation, s since 1970
        std::function<std::string()> busy;                          // why nobody can take orders now, or empty
    };

    // The orders arrive in the thread of `owner`, which has to own this.
    Tasking(Federation& federation, sen::NativeObject& owner, World world, double reportEvery);
    SEN_NOCOPY_NOMOVE(Tasking)

    void update(double seconds);

private:
    // A piece of an order that the pilot can fly in one go.
    struct Leg {
        std::function<Reply(const Taskee&)> begin;
        // Whether it is done, so many seconds after it began. Without it, it is done when the pilot begins something else by itself.
        std::function<bool(const Taskee&, double)> over;
        bool steers = true; // it takes the aircraft somewhere. Only one order at a time can.
    };
    struct Plan {
        std::string what;     // as the pilot says it
        std::string wrong;    // why it cannot be flown at all, or empty
        std::vector<Leg> legs;
        bool leaves = false;  // nothing of it goes on afterwards
        double lasts = 0, every = 0; // s: starts again until it has taken `lasts`, but not more often than `every`
        std::optional<flight::GeoPoint> wait; // where to circle in between
    };
    struct Task {
        Id id, taskee;
        hla::MaybeString tasker;
        std::string from;     // who gave it
        bool concurrent = false;
        double start = 0;     // s since 1970, or 0 for at once
        Plan plan;
        std::size_t leg = 0;
        bool rising = false;  // it has to take off first
        bool waits = false;   // for its next round
        double legTime = 0, roundTime = 0, time = 0; // s
        unsigned changes = 0, redirected = 0; // of the pilot, when the leg began
        bool steers() const;
    };
    struct Board {
        std::deque<Task> waiting;
        std::vector<Task> running;
        std::set<Id> known; // every order so far, as one that comes twice counts once
        rpr::DamageStatusEnum32 damage = rpr::DamageStatusEnum32::noDamage;
    };

    std::vector<sen::ConnectionGuard> connect(federation::ParticipantInterface& other, const std::string& name);

    void take(Task task, const netn::Datetime18& when);
    Reply start(Task& task, const Taskee& taskee);
    Reply begin(Task& task, const Leg& leg, const Taskee& taskee);
    // Goes on with a task. Returns how it ended, if it did.
    std::optional<netn::TaskStatusEnum32> fly(Task& task, const Taskee& taskee, double seconds, std::string& why);
    void finish(const Task& task, netn::TaskStatusEnum32 status, const std::string& why, const std::optional<Taskee>& taskee);
    void cancel(const Id& taskee, const std::function<bool(const Task&)>& which);
    void tell(const Task& task, netn::TaskStatusEnum32 status, const std::string& comment = {});
    void reportAll(double seconds);
    void answerCapabilities(const Id& question, const Id& taskee, const hla::MaybeString& tasker);

    Leg route(std::function<std::vector<flight::GeoPoint>(const Taskee&)> points) const;
    Leg circle(const flight::GeoPoint& at, double seconds) const;
    std::vector<flight::Waypoint> toRoute(const std::vector<flight::GeoPoint>& points) const;

    Federation& federation_;
    sen::NativeObject& owner_;
    World world_;
    double reportEvery_, sinceReport_ = 0;
    std::map<Id, Board> boards_;
};

} // namespace talos
