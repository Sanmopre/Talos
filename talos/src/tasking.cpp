#include "tasking.h"

#include "convert.h"

#include "sen/util/dr/dead_reckoner.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <type_traits>
#include <utility>

namespace talos {

using netn::TaskStatusEnum32;

namespace {

constexpr double kThere = 1000;       // m: MoveToEntity is done when it is this near
constexpr double kBeside = 300;       // m behind whom it was sent to
constexpr double kHeadingOff = 0.035; // rad, 2 degrees
constexpr double kAltitudeOff = 30;   // m
constexpr double kClimbOff = 2.5;     // m/s
constexpr double kSpeedOff = 3;       // m/s
constexpr double kFlyable = 150;      // m above the ground. A place below that is one on the ground, and only says where to go.

// The orders that the pilots know, by their names in the FOM. All others are refused.
constexpr std::array kTasks {"FireAtEntity", "FollowEntity", "Move", "MoveToEntity", "MoveToLocation", "Observe", "Patrol", "PatrolRepeating",
                             "SetOrderedAltitude", "SetOrderedSpeed", "TurnToHeading", "Wait"};
constexpr std::array kReports {"DamageStatusReport", "PositionStatusReport", "TaskStatusReport"};

// An event of sen has the name of its interaction, but for the first letter.
std::string eventName(std::string name)
{
    name[0] = static_cast<char>(std::tolower(static_cast<unsigned char>(name[0])));
    return name;
}

flight::GeoPoint pointOf(const rpr::WorldLocationStruct& location)
{
    const auto at = sen::util::impl::toLla(sen::util::Location {double(location.x), double(location.y), double(location.z)});
    return {double(at.latitude), double(at.longitude), double(at.altitude)};
}

bool sound(const flight::GeoPoint& p) { return std::isfinite(p.lat + p.lon + p.alt) && std::abs(p.lat) <= 85 && p.alt > -1000 && p.alt < 100000; }

std::vector<flight::GeoPoint> pointsOf(const netn::ArrayOfWorldLocationStruct& path)
{
    std::vector<flight::GeoPoint> points;
    for (const auto& location : path) points.push_back(pointOf(location));
    return points;
}
std::vector<flight::GeoPoint> pointsOf(const netn::MaybeArrayOfWorldLocationStruct& path) { return path ? pointsOf(*path) : std::vector<flight::GeoPoint> {}; }

std::size_t nearest(const std::vector<flight::GeoPoint>& path, const flight::GeoPoint& to)
{
    return static_cast<std::size_t>(std::min_element(path.begin(), path.end(), [&](const auto& a, const auto& b) {
        return flight::distance(a, to) < flight::distance(b, to);
    }) - path.begin());
}

// The part of the path to fly: from the point nearest to here up to the one nearest to the destination.
std::vector<flight::GeoPoint> along(const std::vector<flight::GeoPoint>& path, const flight::GeoPoint& from, const flight::GeoPoint& to)
{
    std::vector<flight::GeoPoint> part;
    if (path.empty()) return part;
    const std::size_t first = nearest(path, from), last = nearest(path, to);
    for (std::size_t i = first;; i += i < last ? 1 : -1) {
        part.push_back(path[i]);
        if (i == last) return part;
    }
}

// The middle of an area, and how far it reaches across.
std::pair<flight::GeoPoint, double> extentOf(const netn::AreaVariantStruct& area)
{
    double south = 90, north = -90, west = 180, east = -180, radius = 0;
    const auto include = [&](const auto& p) {
        south = std::min(south, double(p.latitude)), north = std::max(north, double(p.latitude));
        west = std::min(west, double(p.longitude)), east = std::max(east, double(p.longitude));
    };
    std::visit([&](const auto& shape) {
        using Shape = std::decay_t<decltype(shape)>;
        if constexpr (std::is_same_v<Shape, netn::GeodeticCircle>) {
            include(shape.centerPoint);
            radius = double(shape.radius);
        } else if constexpr (std::is_same_v<Shape, netn::GeodeticQuadrangle>) {
            include(shape.point1), include(shape.point2);
        } else {
            for (const auto& p : shape) include(p);
        }
    }, area);
    const flight::GeoPoint middle {(south + north) / 2, (west + east) / 2, 0};
    const double high = flight::distance({south, middle.lon, 0}, {north, middle.lon, 0}), wide = flight::distance({middle.lat, west, 0}, {middle.lat, east, 0});
    return {middle, std::max({2 * radius, high, wide})};
}

double courseOf(const Taskee& taskee)
{
    const flight::Vec3& v = taskee.flying->state().airVelocity;
    return std::atan2(v.y, v.x);
}

std::string feet(double metres) { return std::to_string(std::lround(metres / flight::kFoot)) + " ft"; }
std::string degrees(double radians) { return std::to_string(std::lround(toBearing(radians)) % 360) + " degrees"; }

} // namespace

bool Tasking::Task::steers() const
{
    return std::any_of(plan.legs.begin(), plan.legs.end(), [](const Leg& l) { return l.steers; });
}

Tasking::Tasking(Federation& federation, sen::NativeObject& owner, World world, double reportEvery)
    : federation_(federation), owner_(owner), world_(std::move(world)), reportEvery_(reportEvery)
{
    federation_.listen([this](federation::ParticipantInterface& other, const std::string& name) { return connect(other, name); });
}

// ---------------------------------------------------------------------------------------------------- what the orders mean

std::vector<flight::Waypoint> Tasking::toRoute(const std::vector<flight::GeoPoint>& points) const
{
    std::vector<flight::Waypoint> route;
    for (const flight::GeoPoint& p : points) route.push_back({p, p.alt >= world_.ground(p) + kFlyable, {}});
    return route;
}

Tasking::Leg Tasking::route(std::function<std::vector<flight::GeoPoint>(const Taskee&)> points) const
{
    return {[this, points = std::move(points)](const Taskee& t) {
        return t.orders->tell({}, [route = toRoute(points(t))](flight::Pilot& p) { return p.flyRoute(route, false); });
    }, {}};
}

Tasking::Leg Tasking::circle(const flight::GeoPoint& at, double seconds) const
{
    // With an altitude of 0 it circles where it is.
    return {[at](const Taskee& t) {
        const flight::GeoPoint centre = at.alt > 0 ? at : t.flying->state().position;
        const double v = t.flying->state().airspeed, radius = std::max(3000.0, 2.5 * v * v / (flight::kGravity * std::tan(t.flying->model().bank)));
        return t.orders->tell({}, [=](flight::Pilot& p) { return p.orbit(centre, radius, true); });
    }, [seconds](const Taskee&, double t) { return seconds > 0 && t >= seconds; }};
}

std::vector<sen::ConnectionGuard> Tasking::connect(federation::ParticipantInterface& other, const std::string& name)
{
    std::vector<sen::ConnectionGuard> connections;

    // Every order begins with the same seven things. `plan` makes something of the rest.
    const auto on = [&](auto connectTo, auto plan) {
        connections.push_back((other.*connectTo)({&owner_, [this, name, plan](const netn::TransactionId& id, const netn::UUID& taskee, const hla::MaybeString& tasker,
                                                                             const netn::Datetime18& when, const hla::MaybeString&, const netn::TaskModeEnum8& mode,
                                                                             const netn::MaybeArrayOfText64&, const auto&... rest) {
            Task task;
            task.id = toId(id), task.taskee = toId(taskee), task.tasker = tasker, task.from = name;
            if (!world_.find(task.taskee)) return; // somebody else's
            task.concurrent = mode == netn::TaskModeEnum8::concurrentMode;
            task.plan = plan(rest...);
            take(std::move(task), when);
        }}));
    };
    using P = federation::ParticipantInterface;
    const auto refuse = [](std::string what, std::string why) {
        Plan plan;
        plan.what = std::move(what), plan.wrong = std::move(why);
        return plan;
    };
    const auto lasting = [](double duration) { return [duration](const Taskee&, double t) { return duration > 0 && t >= duration; }; };

    const auto heading = [=](double to, std::string what, std::function<bool(const Taskee&, double)> over) {
        if (!std::isfinite(to)) return refuse(std::move(what), "that is not a heading");
        Plan plan;
        plan.what = std::move(what);
        plan.legs.push_back({[to](const Taskee& t) { return t.orders->tell({to}, [to](flight::Pilot& p) { return p.setHeading(to, flight::Side::shortest); }); }, std::move(over)});
        return plan;
    };
    on(&P::onTurnToHeading, [=](const auto& to) {
        const double h = double(to);
        return heading(h, "turn to " + degrees(h), [h](const Taskee& t, double) { return std::abs(flight::wrapPi(courseOf(t) - h)) < kHeadingOff; });
    });
    on(&P::onMove, [=](const auto& direction, const auto& duration) {
        return heading(double(direction), "fly " + degrees(double(direction)), lasting(double(duration)));
    });

    on(&P::onSetOrderedAltitude, [=](const auto& altitude, const auto& type) {
        const double wanted = double(altitude);
        const bool aboveGround = type == netn::AltitudeTypeEnum8::agl;
        Plan plan;
        plan.what = "go to " + feet(wanted) + (aboveGround ? " above the ground" : "");
        plan.legs.push_back({[=](const Taskee& t) {
            const double to = wanted + (aboveGround ? world_.ground(t.flying->state().position) : 0);
            return t.orders->tell({to}, [to](flight::Pilot& p) { return p.setAltitude(to); });
        }, [](const Taskee& t, double) {
            const flight::State& s = t.flying->state();
            return std::abs(s.position.alt - t.flying->pilot().targetAltitude()) < kAltitudeOff && std::abs(s.velocity.z) < kClimbOff;
        }, false});
        return plan;
    });
    on(&P::onSetOrderedSpeed, [=](const auto& speed) {
        const double wanted = double(speed);
        Plan plan;
        plan.what = "fly at " + std::to_string(std::isfinite(wanted) ? std::lround(wanted / flight::kKnot) : 0) + " kt";
        // The order means the speed through the air. Pilots go by the calibrated one, which is less up high.
        plan.legs.push_back({[wanted](const Taskee& t) {
            const double to = wanted * t.flying->state().calibrated / t.flying->state().airspeed;
            return t.orders->tell({to}, [to](flight::Pilot& p) { return p.setSpeed(to); });
        }, [](const Taskee& t, double) { return std::abs(t.flying->state().calibrated - t.flying->pilot().targetSpeed()) < kSpeedOff; }, false});
        return plan;
    });

    const auto follow = [=](const std::string& whom, double right, double behind, double above, std::function<bool(const Taskee&, double)> over) {
        return Leg {[=](const Taskee& t) -> Reply {
            if (whom == t.orders->getName()) return {false, "it cannot follow itself"};
            if (!world_.where(whom)) return {false, whom + " is gone"};
            return t.orders->tell({right, behind, above}, [=](flight::Pilot& p) { return p.joinFormation(whom, right, behind, above); });
        }, over};
    };
    on(&P::onFollowEntity, [=](const auto& entity, const auto& behind, const auto& right, const auto& above, const auto& duration) {
        const std::string whom = world_.nameOf(toId(entity));
        if (whom.empty()) return refuse("follow somebody", "nobody here has that UUID");
        Plan plan;
        plan.what = "follow " + whom;
        plan.leaves = true;
        plan.legs.push_back(follow(whom, double(right), double(behind), double(above), lasting(double(duration))));
        return plan;
    });
    on(&P::onMoveToEntity, [=](const auto& entity, const auto& path, const auto&, const auto& pathId) {
        const std::string whom = world_.nameOf(toId(entity));
        if (whom.empty()) return refuse("go to somebody", "nobody here has that UUID");
        if (pathId && !path) return refuse("go to " + whom, "a path has to come with its points: there are no NETN-SE objects here");
        Plan plan;
        plan.what = "go to " + whom;
        plan.leaves = true;
        const auto points = pointsOf(path);
        if (!std::all_of(points.begin(), points.end(), sound)) return refuse(plan.what, "that path is not on the map");
        if (!points.empty()) plan.legs.push_back(route([=](const Taskee& t) {
            const auto there = world_.where(whom);
            return along(points, t.flying->state().position, there ? *there : points.back());
        }));
        plan.legs.push_back(follow(whom, 0, kBeside, 0, [=](const Taskee& t, double) {
            const auto there = world_.where(whom);
            return there && flight::distance(*there, t.flying->state().position) < kThere;
        }));
        return plan;
    });
    on(&P::onMoveToLocation, [=](const auto& location, const auto& path, const auto&, const auto& pathId, const auto&) {
        const flight::GeoPoint to = pointOf(location);
        Plan plan;
        plan.what = "go to a place";
        auto points = pointsOf(path);
        if (pathId && !path) return refuse(plan.what, "a path has to come with its points: there are no NETN-SE objects here");
        if (!sound(to) || !std::all_of(points.begin(), points.end(), sound)) return refuse(plan.what, "that is not on the map");
        plan.legs.push_back(route([=](const Taskee& t) {
            auto way = along(points, t.flying->state().position, to);
            way.push_back(to);
            return way;
        }));
        return plan;
    });

    const auto patrol = [=](const netn::ArrayOfWorldLocationStruct& path, netn::PatrolTypeEnum32 type, const netn::MaybeUUID& pathId) {
        Plan plan;
        plan.what = "patrol";
        auto points = pointsOf(path);
        if (points.size() < 2)
            return refuse(plan.what, pathId ? "a path has to come with its points: there are no NETN-SE objects here" : "a patrol needs at least two points");
        if (!std::all_of(points.begin(), points.end(), sound)) return refuse(plan.what, "that path is not on the map");
        plan.wait = points.front();
        if (type == netn::PatrolTypeEnum32::reverse) points.insert(points.end(), points.rbegin() + 1, points.rend());
        else if (type == netn::PatrolTypeEnum32::circle) points.push_back(points.front());
        plan.legs.push_back(route([points](const Taskee&) { return points; }));
        return plan;
    };
    on(&P::onPatrol, [=](const auto& path, const auto& type, const auto&, const auto& pathId) { return patrol(path, type, pathId); });
    on(&P::onPatrolRepeating, [=](const auto& path, const auto& type, const auto&, const auto& pathId, const auto& duration, const auto& interval) {
        Plan plan = patrol(path, type, pathId);
        plan.lasts = double(duration), plan.every = double(interval);
        return plan;
    });
    on(&P::onObserve, [=](const auto& area) {
        const auto [middle, across] = extentOf(area);
        if (!sound(middle) || !std::isfinite(across)) return refuse("look over an area", "that is not on the map");
        const double size = std::max(2000.0, across), spacing = std::max(1000.0, size / 6);
        Plan plan;
        plan.what = "look over an area";
        plan.legs.push_back({[=, middle = middle](const Taskee& t) {
            return t.orders->tell({}, [=](flight::Pilot& p) { return p.search(flight::Search::ladder, middle, courseOf(t), size, spacing); });
        }, {}});
        return plan;
    });
    on(&P::onWait, [=](const auto& duration) {
        Plan plan;
        plan.what = "wait";
        plan.leaves = true;
        plan.legs.push_back(circle({}, double(duration)));
        return plan;
    });
    // The missile is the one of the page: it is there to be seen, and harms nobody.
    on(&P::onFireAtEntity, [=](const auto& target) {
        const std::string whom = world_.nameOf(toId(target));
        if (whom.empty()) return refuse("fire at somebody", "nobody here has that UUID");
        Plan plan;
        plan.what = "fire at " + whom;
        plan.legs.push_back({[=](const Taskee& t) -> Reply {
            if (whom == t.orders->getName()) return {false, "it cannot fire at itself"};
            return toReply(t.flying->fireMissile(whom));
        }, [](const Taskee&, double) { return true; }, false});
        return plan;
    });

    // All that is left is for tanks and engineers.
    const sen::Object& object = other.asObject();
    for (const auto& event : object.getClass()->getEvents(sen::ClassType::SearchMode::includeParents)) {
        const auto args = event->getArgs();
        const bool task = args.size() >= 7 && args[0].name == "taskId" && args[3].name == "startWhen";
        if (!task || std::any_of(kTasks.begin(), kTasks.end(), [&](const char* known) { return event->getName() == eventName(known); })) continue;
        connections.push_back(other.asObject().onEventUntyped(event.get(), {&owner_, [this, name, what = std::string(event->getName())](const sen::VarList& values) {
            Task task;
            task.id = toId(sen::toValue<netn::TransactionId>(values[0])), task.taskee = toId(sen::toValue<netn::UUID>(values[1]));
            task.tasker = sen::toValue<hla::MaybeString>(values[2]), task.from = name;
            if (!world_.find(task.taskee)) return;
            task.plan.what = what, task.plan.wrong = "an aircraft of TALOS cannot do that";
            take(std::move(task), {});
        }}));
    }

    connections.push_back(other.onCancelAllTasks({&owner_, [this](const netn::TransactionId&, const netn::UUID& taskee, const hla::MaybeString&, const netn::MaybeArrayOfText64&) {
        cancel(toId(taskee), [](const Task&) { return true; });
    }}));
    connections.push_back(other.onCancelSpecifiedTasks({&owner_, [this](const netn::TransactionId&, const netn::UUID& taskee, const hla::MaybeString&, const netn::MaybeArrayOfText64&,
                                                                       const netn::ArrayOfTaskIds& tasks) {
        std::set<Id> ids;
        for (const auto& id : tasks) ids.insert(toId(id));
        cancel(toId(taskee), [&](const Task& task) { return ids.count(task.id) > 0; });
    }}));
    connections.push_back(other.onQuerySupportedCapabilities({&owner_, [this](const netn::TransactionId& id, const netn::UUID& taskee, const hla::MaybeString& tasker) {
        answerCapabilities(toId(id), toId(taskee), tasker);
    }}));
    return connections;
}

// ---------------------------------------------------------------------------------------------------- one after the other

void Tasking::take(Task task, const netn::Datetime18& when)
{
    Board& board = boards_[task.taskee];
    if (!board.known.insert(task.id).second) return;
    const std::optional<Taskee> taskee = world_.find(task.taskee);
    const std::optional<double> start = readDatetime(when);
    if (task.plan.wrong.empty()) task.plan.wrong = !start ? "its time to start is not a date" : world_.busy();
    if (!task.plan.wrong.empty()) return finish(task, TaskStatusEnum32::refused, task.plan.wrong, taskee);
    task.start = *start;

    const bool later = task.start > world_.now();
    const bool steered = std::any_of(board.running.begin(), board.running.end(), [](const Task& t) { return t.steers(); });
    const bool queued = !task.concurrent && (!board.waiting.empty() || std::any_of(board.running.begin(), board.running.end(), [](const Task& t) { return !t.concurrent; }));
    if (task.concurrent && !later && task.steers() && steered) return finish(task, TaskStatusEnum32::refused, "it is on its way for another order", taskee);
    if (later || queued || (task.steers() && steered)) {
        tell(task, TaskStatusEnum32::accepted);
        taskee->orders->news("order from " + task.from + ", for later: " + task.plan.what);
        board.waiting.push_back(std::move(task));
        return;
    }
    if (const Reply reply = this->start(task, *taskee); !reply.accepted) return finish(task, TaskStatusEnum32::refused, reply.message, taskee);
    tell(task, TaskStatusEnum32::accepted);
    tell(task, TaskStatusEnum32::executing);
    taskee->orders->news("order from " + task.from + ": " + task.plan.what);
    board.running.push_back(std::move(task));
}

Reply Tasking::start(Task& task, const Taskee& taskee)
{
    flight::Pilot& pilot = taskee.flying->pilot();
    if (!pilot.departing()) return begin(task, task.plan.legs.front(), taskee);
    // Who stands on a runway takes off first, by itself if nobody has told it to.
    const flight::Runway* runway = pilot.runway();
    if (const auto reply = pilot.takeOff(std::min(runway->start.alt + 3000 * flight::kFoot, taskee.flying->model().ceiling)); !reply.accepted && !pilot.runway())
        return toReply(reply);
    task.rising = true;
    return {true, "taking off first"};
}

Reply Tasking::begin(Task& task, const Leg& leg, const Taskee& taskee)
{
    const Reply reply = leg.begin(taskee);
    task.legTime = 0;
    task.changes = taskee.flying->pilot().changes();
    task.redirected = taskee.orders->redirected();
    return reply;
}

std::optional<TaskStatusEnum32> Tasking::fly(Task& task, const Taskee& taskee, double seconds, std::string& why)
{
    task.time += seconds, task.legTime += seconds, task.roundTime += seconds;
    const auto next = [&](const Leg& leg) -> std::optional<TaskStatusEnum32> {
        const Reply reply = begin(task, leg, taskee);
        if (reply.accepted) return {};
        why = reply.message;
        return TaskStatusEnum32::error;
    };
    const flight::Pilot& pilot = taskee.flying->pilot();
    const auto& legs = task.plan.legs;
    if (task.rising) {
        if (pilot.departing()) return {};
        task.rising = false;
        return next(legs.front());
    }
    const bool another = pilot.changes() != task.changes;
    if (task.waits) {
        if (taskee.orders->redirected() != task.redirected) return why = "somebody else gave it another order", TaskStatusEnum32::cancelled;
        if (another) return why = "the pilot had to break off", TaskStatusEnum32::error;
        if (task.roundTime < task.plan.every) return {};
        task.waits = false;
        task.roundTime = 0;
        return next(legs[task.leg = 0]);
    }
    const Leg& leg = legs[task.leg];
    if (leg.steers && taskee.orders->redirected() != task.redirected) return why = "somebody else gave it another order", TaskStatusEnum32::cancelled;
    if (leg.over ? !leg.over(taskee, task.legTime) : !another) {
        if (leg.steers && another) return why = "the pilot had to break off: " + pilot.task(), TaskStatusEnum32::error;
        return {};
    }
    if (++task.leg < legs.size()) return next(legs[task.leg]);
    if (task.time >= task.plan.lasts) return TaskStatusEnum32::completed;
    if (task.roundTime < task.plan.every && task.plan.wait) {
        task.waits = true;
        flight::GeoPoint at = *task.plan.wait;
        at.alt = std::max(1.0, at.alt);
        return next(circle(at, 0));
    }
    task.roundTime = 0;
    return next(legs[task.leg = 0]);
}

void Tasking::update(double seconds)
{
    if (!world_.busy().empty()) return;
    for (auto it = boards_.begin(); it != boards_.end();) {
        Board& board = it->second;
        const std::optional<Taskee> taskee = world_.find(it->first);
        if (!taskee) {
            for (const Task& task : board.running) finish(task, TaskStatusEnum32::error, "the aircraft is gone", {});
            for (const Task& task : board.waiting) finish(task, TaskStatusEnum32::cancelled, "the aircraft is gone", {});
            it = boards_.erase(it);
            continue;
        }
        for (std::size_t i = 0; i < board.running.size();) {
            std::string why;
            const auto end = fly(board.running[i], *taskee, seconds, why);
            if (!end) {
                ++i;
                continue;
            }
            const Task done = std::move(board.running[i]);
            board.running.erase(board.running.begin() + static_cast<std::ptrdiff_t>(i));
            if (done.plan.leaves && *end == TaskStatusEnum32::completed) taskee->orders->tell({}, [](flight::Pilot& p) { return p.levelOff(); });
            finish(done, *end, why, taskee);
        }
        // The first of those that follow each other, and all others whose time has come.
        bool first = true;
        for (std::size_t i = 0; i < board.waiting.size();) {
            Task& task = board.waiting[i];
            const bool inTurn = task.concurrent || std::exchange(first, false);
            const bool blocked = !task.concurrent && std::any_of(board.running.begin(), board.running.end(), [](const Task& t) { return !t.concurrent; });
            const bool steered = task.steers() && std::any_of(board.running.begin(), board.running.end(), [](const Task& t) { return t.steers(); });
            if (!inTurn || blocked || steered || task.start > world_.now()) {
                ++i;
                continue;
            }
            Task now = std::move(task);
            board.waiting.erase(board.waiting.begin() + static_cast<std::ptrdiff_t>(i));
            if (const Reply reply = start(now, *taskee); !reply.accepted) {
                finish(now, TaskStatusEnum32::error, reply.message, taskee);
                continue;
            }
            tell(now, TaskStatusEnum32::executing);
            taskee->orders->news("now for the order from " + now.from + ": " + now.plan.what);
            board.running.push_back(std::move(now));
        }
        ++it;
    }
    reportAll(seconds);
}

void Tasking::cancel(const Id& id, const std::function<bool(const Task&)>& which)
{
    const auto it = boards_.find(id);
    const std::optional<Taskee> taskee = world_.find(id);
    if (it == boards_.end() || !taskee) return;
    Board& board = it->second;
    bool steered = false;
    const auto sweep = [&](auto& tasks) {
        for (std::size_t i = 0; i < tasks.size();) {
            if (!which(tasks[i])) {
                ++i;
                continue;
            }
            const Task task = std::move(tasks[i]);
            tasks.erase(tasks.begin() + static_cast<std::ptrdiff_t>(i));
            finish(task, TaskStatusEnum32::cancelled, "as ordered", taskee);
            if (&tasks == static_cast<const void*>(&board.running)) steered = steered || (task.steers() && !task.rising);
        }
    };
    sweep(board.waiting);
    sweep(board.running);
    if (steered) taskee->orders->tell({}, [](flight::Pilot& p) { return p.levelOff(); });
}

// ---------------------------------------------------------------------------------------------------- reports

void Tasking::finish(const Task& task, TaskStatusEnum32 status, const std::string& why, const std::optional<Taskee>& taskee)
{
    tell(task, status, why);
    if (!taskee) return;
    const char* how = status == TaskStatusEnum32::completed ? "done" : status == TaskStatusEnum32::refused ? "refused" : status == TaskStatusEnum32::cancelled ? "called off" : "given up";
    taskee->orders->news("order from " + task.from + " " + how + ": " + task.plan.what + (why.empty() ? "" : " (" + why + ")"));
}

void Tasking::tell(const Task& task, TaskStatusEnum32 status, const std::string& comment)
{
    federation_.us().taskStatusReport(idAs<netn::TransactionId>(makeId()), idAs<netn::UUID>(task.taskee), task.tasker, {}, idAs<netn::TransactionId>(task.id), status,
                                      toDatetime(world_.now()), comment.empty() ? hla::MaybeString {} : hla::MaybeString {comment});
}

void Tasking::reportAll(double seconds)
{
    if (federation_.others().empty()) return;
    const netn::Datetime18 when = toDatetime(world_.now());
    const bool positions = reportEvery_ > 0 && (sinceReport_ += seconds) >= reportEvery_;
    if (positions) sinceReport_ = 0;
    for (const Taskee& t : world_.all()) {
        const Id id = t.orders->entity()->id();
        const auto damage = t.orders->entity()->getDamageState();
        if (Board& board = boards_[id]; damage != board.damage) {
            board.damage = damage;
            // The first ones mean the same in both.
            federation_.us().damageStatusReport(idAs<netn::TransactionId>(makeId()), when, {}, {}, idAs<netn::UUID>(id), static_cast<netn::DamageStatusEnhancedEnum32>(damage));
        }
        if (!positions) continue;
        const flight::State& s = t.flying->state();
        federation_.us().positionStatusReport(idAs<netn::TransactionId>(makeId()), when, {}, {}, idAs<netn::UUID>(id), locationOf(s.position),
                                              static_cast<f32>(flight::wrap2Pi(s.heading)), static_cast<f32>(std::hypot(s.velocity.x, s.velocity.y)));
    }
}

void Tasking::answerCapabilities(const Id& question, const Id& taskee, const hla::MaybeString& tasker)
{
    if (!world_.find(taskee)) return;
    netn::ArrayOfNames names;
    for (const char* name : kTasks) names.push_back(name);
    for (const char* name : kReports) names.push_back(name);
    for (const char* name : {"QuerySupportedCapabilities", "CapabilitiesSupported"}) names.push_back(name);
    federation_.us().capabilitiesSupported(idAs<netn::TransactionId>(question), idAs<netn::UUID>(taskee), tasker, names);
}

} // namespace talos
