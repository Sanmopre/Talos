#pragma once

#include "surface/coast.h"
#include "surface/ground.h"
#include "surface/model.h"
#include "surface/sea.h"

#include <cstdint>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace surface {

struct Reply {
    bool accepted = false;
    std::string message;
};

// How it moves: NED, m/s, m/s^2 and radians.
struct Motion {
    GeoPoint position;
    Vec3 velocity, acceleration;
    double heading = 0, pitch = 0, roll = 0;
    Vec3 rates; // around its own axes
};

// Somebody else in the simulation, who can be followed and has to be kept clear of.
struct Other {
    std::string name;
    GeoPoint position;
    Vec3 velocity;
    double heading = 0;
    bool atSea = false, onLand = false;
};

// What is around a ship or a vehicle.
struct Surroundings {
    Ground& ground;
    const Coast& coast;
    const Sea& sea;
    const std::vector<Other>& others;
};

enum class Level { good, off, warning, alarm };

// One number of one of the systems on board.
struct Gauge {
    std::string system, name;
    double value = 0;
    std::string unit;
    Level level = Level::good;
};

struct Trouble {
    Failure failure;
    int engine = -1; // which one, or -1
    bool burning = false;
};

enum class Lights { off, normal, blackout };

// What it was told to do.
enum class Task { stopped, course, route, follow, hold, anchor };

struct Shaft { double power = 0, rpm = 0; bool running = false; }; // power: 0..1 of what it can do

// A ship or a vehicle with its crew. Orders say what to do; the crew moves the rudder, the wheel and the throttles, and physics do the rest.
// Nothing sets its position or speed after it has appeared.
class Unit {
public:
    Unit(std::string name, const Model& model, const GeoPoint& at, double heading, std::uint32_t seed);
    virtual ~Unit() = default;
    Unit(const Unit&) = delete;
    Unit& operator=(const Unit&) = delete;

    virtual void step(double seconds, Surroundings& around) = 0;

    const std::string& name() const { return name_; }
    const Model& model() const { return model_; }
    const Motion& motion() const { return motion_; }

    // Orders. The heading is where it goes over the ground, in radians; a speed of 0 is the usual one.
    Reply steer(double heading, double speed);
    Reply setSpeed(double speed);
    Reply followRoute(std::vector<GeoPoint> route, bool repeat, const Coast& coast);
    Reply follow(const std::string& leader, double right, double behind);
    Reply hold(const GeoPoint& at, const Coast& coast);
    virtual Reply anchor() { return {false, "only ships have an anchor"}; }
    Reply stop();
    // Turns the turret to a bearing, where it stays however the hull turns.
    Reply aim(double bearing, double elevation);
    Reply stow();
    Reply setLights(Lights lights);
    Reply openHatch(bool open);
    virtual Reply fail(Failure failure, int engine) = 0;
    virtual Reply repair() = 0;

    Task task() const { return task_; }
    // What it is busy with, in words.
    const std::string& phase() const { return phase_; }
    const std::vector<GeoPoint>& route() const { return route_; }
    std::size_t next() const { return next_; }
    const std::string& leader() const { return leader_; }
    const std::string& avoiding() const { return avoiding_; }
    double wantedSpeed() const { return wantedSpeed_; }
    double wantedHeading() const { return wantedHeading_; }

    Lights lights() const { return lights_; }
    bool braking() const { return braking_; }
    bool hatchOpen() const { return hatch_; }
    double turret() const { return turret_; } // rad from the bow to the right
    double gun() const { return gun_; }       // rad up
    double wheel() const { return wheel_; }   // rad, the rudder or the front wheels, positive to the right
    double fuel() const { return fuel_; }
    virtual double fuelCapacity() const = 0;
    virtual bool powered() const = 0; // whether there is electricity
    virtual std::vector<Shaft> shafts() const = 0;
    virtual std::vector<Gauge> gauges() const = 0;
    virtual double damage() const = 0; // 0 whole .. 1 lost
    const std::vector<Trouble>& troubles() const { return troubles_; }
    bool burning() const;
    bool has(Failure failure) const;
    // Gone for good, such as a ship that has sunk.
    bool lost() const { return lost_; }

    std::vector<std::string> takeNews() { return std::exchange(news_, {}); }

protected:
    void say(std::string text) { news_.push_back(std::move(text)); }
    void begin(Task task, std::string phase);
    void turnTurret(double seconds);
    const Trouble* find(Failure failure, int engine = -1) const;
    double random(); // 0..1
    // The way to the place next to the leader: where it is and how fast it moves, or nothing while the leader is not there.
    struct Station { GeoPoint at; Vec3 velocity; };
    std::optional<Station> station(const Surroundings& around) const;

    std::string name_;
    Model model_;
    Motion motion_;
    Task task_ = Task::stopped;
    std::string phase_ = "stopped";
    std::vector<GeoPoint> route_;
    std::size_t next_ = 0;
    bool repeat_ = false;
    std::string leader_, avoiding_;
    double right_ = 0, behind_ = 0;
    GeoPoint place_; // to hold
    GeoPoint from_;  // where the leg of the route begins
    double wantedSpeed_ = 0, wantedHeading_ = 0;

    Lights lights_ = Lights::normal;
    bool braking_ = false, hatch_ = false;
    std::optional<double> aim_; // bearing
    double aimUp_ = 0;
    double turret_ = 0, gun_ = 0, wheel_ = 0;
    double fuel_ = 0;
    std::vector<Trouble> troubles_;
    bool lost_ = false;

private:
    std::vector<std::string> news_;
    std::uint32_t seed_;
};

} // namespace surface
