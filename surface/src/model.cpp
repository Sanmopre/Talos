#include "surface/model.h"

#include "flight/math.h"

#include <input_output/FGXMLElement.h>
#include <input_output/FGXMLFileRead.h>
#include <simgear/misc/sg_path.hxx>

#include <algorithm>
#include <sstream>
#include <stdexcept>

namespace surface {

using flight::kDeg;
using flight::kKnot;
using flight::kPi;

namespace {

constexpr double kKmh = 1 / 3.6, kRpm = 2 * kPi / 60;

class Reader {
public:
    Reader(JSBSim::Element* parent, const char* name, const std::string& file) : element_(parent->FindElement(name)), where_(file + ": <" + name + ">")
    {
        if (!element_) throw std::runtime_error(where_ + " is missing");
    }
    double operator()(const char* key, double unit = 1) const
    {
        if (!element_->HasAttribute(key)) throw std::runtime_error(where_ + ": missing '" + key + "'");
        return element_->GetAttributeValueAsNumber(key) * unit;
    }
    double or_(const char* key, double usual, double unit = 1) const { return element_->HasAttribute(key) ? (*this)(key, unit) : usual; }
    std::string text(const char* key) const { return element_->GetAttributeValue(key); }

private:
    JSBSim::Element* element_;
    std::string where_;
};

std::vector<double> numbers(std::string text)
{
    std::replace(text.begin(), text.end(), '.', ' ');
    std::istringstream in(text);
    std::vector<double> list;
    for (double v = 0; in >> v;) list.push_back(v);
    return list;
}

} // namespace

std::vector<Failure> Model::failures() const
{
    std::vector<Failure> list {Failure::engineFailure, Failure::engineFire, Failure::fuelLeak, Failure::steeringStuck, Failure::powerLoss};
    if (vessel) list.push_back(Failure::flooding);
    else list.insert(list.end(), {Failure::trackLost, Failure::coolantLeak, Failure::brakeFailure});
    return list;
}

Model loadModel(const std::filesystem::path& file)
{
    JSBSim::FGXMLFileRead reader;
    JSBSim::Element* root = reader.LoadXMLDocument(SGPath(file.string()), false);
    const std::string where = file.filename().string();
    if (!root || (root->GetName() != "vessel" && root->GetName() != "vehicle")) throw std::runtime_error(where + ": neither a ship nor a vehicle");

    Model m;
    m.id = file.stem().string();
    m.name = root->GetAttributeValue("name");
    m.category = root->GetAttributeValue("category");
    m.shape = root->GetAttributeValue("shape");
    m.vessel = root->GetName() == "vessel";
    const auto dis = numbers(root->GetAttributeValue("dis"));
    if (m.name.empty() || m.category.empty() || m.shape.empty() || dis.size() != m.dis.size()) throw std::runtime_error(where + ": needs a name, category, shape and dis with 7 numbers");
    std::transform(dis.begin(), dis.end(), m.dis.begin(), [](double v) { return static_cast<int>(v); });

    const Reader size(root, "size", where);
    m.length = size("length-m");
    m.beam = size("beam-m");
    m.height = size("height-m");
    if (root->FindElement("turret")) {
        const Reader turret(root, "turret", where);
        m.turret = true;
        m.turretRate = turret("rate-deg-s", kDeg);
        m.gunLow = turret("lowest-deg", kDeg);
        m.gunHigh = turret("highest-deg", kDeg);
    }

    if (m.vessel) {
        VesselModel& v = m.ship;
        const Reader hull(root, "hull", where), drive(root, "propulsion", where), steering(root, "steering", where), power(root, "electrics", where), safety(root, "safety", where);
        v.displacement = hull("displacement-t", 1000);
        v.draught = hull("draught-m");
        v.freeboard = hull("freeboard-m");
        v.rollPeriod = hull("roll-period-s");
        v.stability = hull("metacentric-height-m");
        v.sails = drive.text("kind") == "sails";
        v.maxSpeed = drive("max-speed-kt", kKnot);
        v.cruiseSpeed = drive("cruise-speed-kt", kKnot);
        v.shafts = static_cast<int>(drive("shafts"));
        v.cruise.power = drive("engine-kw", 1000);
        v.cruise.consumption = drive.or_("engine-kg-kwh", 0.21);
        v.boost.power = drive.or_("boost-kw", 0, 1000);
        v.boost.consumption = drive.or_("boost-kg-kwh", 0.24);
        v.boost.turbine = v.boost.power > 0;
        v.fuel = drive("fuel-t", 1000);
        v.shaftSpeed = drive("shaft-rpm", 1.0 / 60);
        v.tacticalDiameter = steering("tactical-diameter-lengths");
        v.rudderRate = steering("rudder-rate-deg-s", kDeg);
        v.thruster = steering.or_("bow-thruster-kn", 0, 1000);
        v.fins = steering.or_("fins", 0) > 0;
        v.generators = static_cast<int>(power("generators"));
        v.generatorPower = power("generator-kw", 1000);
        v.load = power("load-kw", 1000);
        v.radarTurns = power.or_("radar-rpm", 24) / 60;
        v.compartments = static_cast<int>(safety("compartments"));
        v.pumps = safety("pumps-m3-h", 1.0 / 3600);
        v.aisType = static_cast<int>(safety.or_("ais-type", 0));
        if (v.shafts < 1 || v.shafts > 4 || v.compartments < 1) throw std::runtime_error(where + ": it has 1 to 4 shafts and at least one compartment");
        return m;
    }
    VehicleModel& c = m.car;
    const Reader body(root, "body", where), drive(root, "drive", where), limits(root, "limits", where);
    m.hatch = body.or_("hatch", 0) > 0;
    c.mass = body("mass-kg");
    c.wheelbase = body("wheelbase-m");
    c.track = body("track-m");
    c.centre = body("centre-of-mass-m");
    c.springs = body("spring-hz", 2 * kPi);
    c.drag = body("drag-area-m2");
    c.tracked = drive.text("kind") == "tracks";
    c.engine.power = drive("power-kw", 1000);
    c.engine.consumption = drive.or_("engine-kg-kwh", 0.23);
    c.engine.turbine = drive.text("engine") == "turbine";
    c.torque = drive("torque-nm");
    c.idle = drive("idle-rpm", kRpm);
    c.rated = drive("rated-rpm", kRpm);
    c.most = drive("max-rpm", kRpm);
    std::istringstream gears(drive.text("gears"));
    for (double g = 0; gears >> g;) c.gears.push_back(g * drive("final-drive"));
    if (c.gears.empty()) throw std::runtime_error(where + ": no gears");
    c.wheelRadius = drive("wheel-radius-m");
    c.fuel = drive("fuel-kg");
    c.roadSpeed = limits("road-kmh", kKmh);
    c.fieldSpeed = limits("field-kmh", kKmh);
    c.steepest = limits("slope-deg", kDeg);
    c.braking = limits("braking-m-s2");
    c.turningCircle = limits("turning-radius-m");
    c.swims = limits.or_("swim-kmh", 0, kKmh);
    return m;
}

std::vector<Model> loadModels(const std::filesystem::path& folder)
{
    std::vector<Model> models;
    for (const char* kind : {"vessels", "vehicles"})
        for (const auto& entry : std::filesystem::directory_iterator(folder / kind))
            if (entry.path().extension() == ".xml") models.push_back(loadModel(entry.path()));
    std::sort(models.begin(), models.end(), [](const Model& a, const Model& b) { return a.vessel != b.vessel ? a.vessel : a.name < b.name; });
    return models;
}

} // namespace surface
