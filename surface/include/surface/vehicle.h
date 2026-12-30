#pragma once

#include "surface/unit.h"

#include <string>
#include <vector>

namespace surface {

// A vehicle on tracks or wheels. The engine pulls through a converter and gears, the ground holds or lets slip, and the body sways on its
// springs over the slopes and bumps of the ground.
class Vehicle final : public Unit {
public:
    Vehicle(std::string name, const Model& model, const GeoPoint& at, double heading, std::uint32_t seed);

    void step(double seconds, Surroundings& around) override;

    Reply fail(Failure failure, int engine) override;
    Reply repair() override;

    double fuelCapacity() const override { return model_.car.fuel; }
    bool powered() const override { return !has(Failure::powerLoss); }
    std::vector<Shaft> shafts() const override;
    std::vector<Gauge> gauges() const override;
    double damage() const override;

    double speed() const { return u_; }
    int gear() const { return gear_ + 1; }
    Soil soil() const { return soil_; }
    // Whether anybody knows how high the ground is here.
    bool grounded() const { return known_; }

private:
    struct Controls { double throttle = 0, brake = 0, bend = 0; }; // bend: 1/m, positive to the right

    double behindTrail(const Surroundings& around, Vec3& aim); // m that it is too far behind
    void look(double seconds, Surroundings& around); // for the ground, for others and for what lies ahead
    Controls drive(double seconds, const Surroundings& around);
    void run(const Controls& controls, double seconds, const Surroundings& around);
    void sway(double ahead, double aside, double seconds, const Surroundings& around);
    double grip() const;
    double resistance() const; // part of the weight
    bool engineRuns() const { return !engineOff_ && fuel_ > 0; }
    void block(const std::string& why); // stops, and says why once

    double u_ = 0, r_ = 0;           // m/s and rad/s
    int gear_ = 0;
    double shifting_ = 0;            // s until the gear is in
    double turning_ = 0;             // rad/s of the engine
    double power_ = 0;               // W, now
    double warm_ = 70;               // degrees Celsius
    double heat_ = 0;                // 0..1, of a fire
    bool engineOff_ = false, dry_ = false;
    Soil soil_ = Soil::unknown;
    bool known_ = false;
    double slopeAhead_ = 0, slopeAside_ = 0; // rad: nose up, right side down
    double level_ = 0;               // m, the ground below
    double z_ = 0, zRate_ = 0, pitch_ = 0, pitchRate_ = 0, roll_ = 0, rollRate_ = 0; // of the body
    double gone_ = 0;                // m driven
    double bump_ = 0;                // where on the bumps it began
    double untilLook_ = 0;
    double most_ = 1e9;              // m/s that what lies ahead allows
    struct Passing { std::string who; double side = 0, bearing = 0; }; // 1 on their right side, and rad from the nose to the gap
    Passing passing_;                // somebody who stands in the way
    std::vector<GeoPoint> trail_;    // of the leader, to drive in the same tracks
    std::string trailOf_;
    std::string blocked_;            // why it cannot go on
};

} // namespace surface
