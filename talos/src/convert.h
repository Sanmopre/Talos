#pragma once

#include "stl/talos/talos.stl.h"

#include "flight/airports.h"
#include "flight/fleet.h"

#include "rpr/rpr-physical_v2.0.xml.h"

#include "sen/core/base/timestamp.h"
#include "sen/util/dr/algorithms.h"

#include <cstdint>

// From the units of the flight library (SI, radians) to the ones on the bus, and back.
namespace talos {

double toRadians(double degrees);
double toDegrees(double radians);
// 0..360
double toBearing(double radians);

flight::Side toFlight(Side side);
flight::Figure toFlight(Figure figure);
flight::Exercise toFlight(Exercise exercise);
flight::Failure toFlight(Failure failure);
flight::Search toFlight(SearchPattern pattern);
flight::Tactic toFlight(Tactic tactic);
flight::TeamOrder toFlight(const TeamOrder& order);
flight::Weather toFlight(const Weather& weather);
flight::Start toFlight(const Start& start, const flight::Model& model);

ModelInfo describe(const flight::Model& model);
AirportInfo describe(const flight::Airport& airport, const flight::GeoPoint& from);
Instruments readInstruments(const flight::Aircraft& aircraft);
TroubleList readTroubles(const flight::Systems& systems);
Mission readMission(const flight::Pilot& pilot);
Sensors readSensors(const flight::SensorPicture& picture);
Reply toReply(const flight::Reply& reply);

// How something moves.
struct Motion {
    flight::GeoPoint position;
    flight::Vec3 velocity, acceleration; // NED, m/s and m/s^2
    double heading = 0, pitch = 0, roll = 0; // radians
    flight::Vec3 rates {}; // around its own axes, rad/s
};
// This movement `late` seconds later, as the FOM wants it. Always with acceleration and rotation, even if they are next to nothing: a
// receiver that smooths changes its ways with the kind of dead reckoning, and that would show.
rpr::SpatialVariantStruct spatialOf(const Motion& motion, double late);
// Positions and velocities in metres along the axes of the earth, as the events of the FOM want it.
rpr::WorldLocationStruct locationOf(const flight::GeoPoint& position);
rpr::VelocityVectorStruct velocityOf(const flight::Vec3& velocity, const flight::GeoPoint& position);

rpr::EntityIdentifierStruct identifier(std::uint16_t number);

} // namespace talos
