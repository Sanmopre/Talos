#pragma once

#include "surface/unit.h"
#include "surface/watch.h"

#include <vector>

namespace surface {

// A ship. The hull moves in three dimensions of freedom on the water (ahead, sideways and turning) and rides the waves in the other three.
// Engines turn shafts, propellers push, the rudder gets its force from the water that flows past it, and what floods weighs it down.
class Vessel final : public Unit {
public:
    Vessel(std::string name, const Model& model, const GeoPoint& at, double heading, std::uint32_t seed);

    void step(double seconds, Surroundings& around) override;

    Reply anchor() override;
    Reply fail(Failure failure, int engine) override;
    Reply repair() override;

    // It appears under way at this speed, m/s.
    void startAt(double speed);

    double fuelCapacity() const override { return model_.ship.fuel; }
    bool powered() const override { return blackout_ <= 0; }
    std::vector<surface::Shaft> shafts() const override;
    std::vector<Gauge> gauges() const override;
    double damage() const override;

    bool anchored() const { return anchor_ == Anchor::down; }
    bool aground() const { return aground_; }
    double speedThroughWater() const { return u_; }
    double sinkage() const { return sunk_; } // m deeper than usual
    double radarTurns() const { return powered() ? model_.ship.radarTurns : 0; }

private:
    enum class Anchor { up, lowering, down, weighing };
    struct Drive {
        double turning = 0;  // of the shaft, 1 at the highest speed, negative astern
        double power = 0;    // W, now
        double boost = 0;    // 0..1, how far the engines for high speed have been started
        double broken = 0;   // whether it failed
        double heat = 0;     // 0..1, of a fire
    };
    struct Compartment { double water = 0, hole = 0, side = 0; }; // m^3, m^2, -1 port to 1 starboard

    void command(double seconds, const Surroundings& around); // the bridge
    void helm(double course, double seconds);
    void telegraph(double speed, double seconds);
    void run(double seconds);  // engines and electricity
    void flood(double seconds);
    void move(double seconds, Surroundings& around);
    double available(const Drive& drive) const; // W

    std::vector<Drive> drives_;
    std::vector<Compartment> compartments_;
    Advice advice_;
    double untilSound_ = 0;     // s until it asks for the ground below again
    double untilLook_ = 0;      // s until the watch looks around again
    double u_ = 0, v_ = 0, r_ = 0; // m/s ahead and to starboard, rad/s
    double order_ = 0, trim_ = 0; // of the shafts, and what the governor adds
    double rudder_ = 0;         // wanted
    double thruster_ = 0;       // -1..1
    double blackout_ = 0;       // s until there is electricity again
    double demand_ = 0;         // W of electricity
    double level_ = 0;          // m, of the water
    bool levelKnown_ = false;
    double x_ = 0, y_ = 0;      // m, for the waves
    double roll_ = 0, rollRate_ = 0, pitch_ = 0, heave_ = 0;
    double sunk_ = 0, list_ = 0, lean_ = 0; // m, rad to starboard, rad with the bow up: from the water inside
    bool sinking_ = false, aground_ = false, dry_ = false;
    Anchor anchor_ = Anchor::up;
    double anchorTime_ = 0;
    GeoPoint anchorAt_;
};

} // namespace surface
