#pragma once

#include <array>
#include <filesystem>
#include <string>
#include <vector>

namespace surface {

// What can go wrong with a ship or a vehicle.
enum class Failure { engineFailure, engineFire, fuelLeak, steeringStuck, powerLoss, flooding, trackLost, coolantLeak, brakeFailure };
inline constexpr int kFailures = 9;

// How one engine room, or the one engine of a vehicle, makes its power.
struct EngineModel {
    double power = 0;          // W, of each engine
    double consumption = 0.21; // kg of fuel for each kWh
    bool turbine = false;
};

struct VesselModel {
    double displacement = 0; // kg
    double draught = 0, freeboard = 0; // m
    double rollPeriod = 10; // s
    double stability = 1;   // m, the metacentric height
    double maxSpeed = 10, cruiseSpeed = 7; // m/s
    int shafts = 1;
    EngineModel cruise, boost; // on each shaft: the ones that always run, and gas turbines or more diesels for high speed, if any
    double fuel = 0;           // kg
    double shaftSpeed = 2;     // turns a second at the highest speed
    double tacticalDiameter = 4; // lengths of the ship, with the rudder hard over
    double rudderRate = 0.05;  // rad/s
    double thruster = 0;       // N, at the bow
    bool fins = false;         // against rolling
    int generators = 2;
    double generatorPower = 0, load = 0; // W, of each, and what the ship needs
    int compartments = 8;      // between bulkheads
    double pumps = 0;          // m^3 a second
    double radarTurns = 0.4;   // a second
    int aisType = 0;           // the kind of ship as AIS has it; 0 for one without AIS
    bool sails = false;
};

struct VehicleModel {
    double mass = 1000;       // kg
    double wheelbase = 3, track = 2, centre = 1; // m: between the axles, between the sides, and the height of the centre of mass
    bool tracked = false;
    EngineModel engine;
    double torque = 0;        // Nm, the most
    double idle = 80, rated = 200, most = 250; // rad/s
    std::vector<double> gears; // with the final drive
    double wheelRadius = 0.5; // m
    double drag = 5;          // m^2, drag coefficient times area
    double roadSpeed = 20, fieldSpeed = 12; // m/s
    double steepest = 0.5;    // rad
    double braking = 5;       // m/s^2
    double turningCircle = 6; // m, the radius
    double fuel = 0;          // kg
    double springs = 8;       // rad/s, of the body on them
    double swims = 0;         // m/s in water, or 0
};

struct Model {
    std::string id, name, category;
    std::string shape;        // which 3D model the page shows
    bool vessel = false;
    std::array<int, 7> dis {};
    double length = 10, beam = 3, height = 3; // m
    bool turret = false;      // with a gun in it
    double turretRate = 0.7;  // rad/s
    double gunLow = -0.17, gunHigh = 0.35; // rad
    bool hatch = false;
    VesselModel ship;
    VehicleModel car;

    double maxSpeed() const { return vessel ? ship.maxSpeed : car.roadSpeed; }
    double cruiseSpeed() const { return vessel ? ship.cruiseSpeed : 0.7 * car.roadSpeed; }
    std::vector<Failure> failures() const;
};

Model loadModel(const std::filesystem::path& file);
// All models in vessels/ and vehicles/ of this folder.
std::vector<Model> loadModels(const std::filesystem::path& folder);

} // namespace surface
