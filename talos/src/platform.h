#pragma once

#include "rpr/rpr-physical_v2.0.xml.h"

#include "sen/core/obj/object.h"
#include "sen/util/dr/dead_reckoner.h"

#include <cmath>
#include <memory>

namespace talos {

// Reads an rpr.Platform by the names of its properties. One that comes from a recording has no C++ class.
class Platform {
public:
    explicit Platform(std::shared_ptr<sen::Object> object) : object_(std::move(object)) {}

    const sen::Object& asObject() const { return *object_; }
    rpr::SpatialVariantStruct getSpatial() const { return read<rpr::SpatialVariantStruct>(spatial_); }
    rpr::ForceIdentifierEnum8 getForceIdentifier() const { return read<rpr::ForceIdentifierEnum8>(force_); }
    rpr::EntityTypeStruct getEntityType() const { return read<rpr::EntityTypeStruct>(type_); }
    rpr::MarkingStruct getMarking() const { return read<rpr::MarkingStruct>(marking_); }

private:
    const sen::Property* find(const char* name) const { return object_->getClass()->searchPropertyByName(name); }

    template <typename T>
    T read(const sen::Property* property) const
    {
        return property ? sen::toValue<T>(object_->getPropertyUntyped(property)) : T {};
    }

    std::shared_ptr<sen::Object> object_;
    const sen::Property* spatial_ = find("spatial");
    const sen::Property* force_ = find("forceIdentifier");
    const sen::Property* type_ = find("entityType");
    const sen::Property* marking_ = find("marking");
};

using Reckoner = sen::util::DeadReckoner<Platform>;

// Where it is at `time`.
inline sen::util::GeodeticSituation situationOf(Reckoner& reckoner, const Platform& platform, sen::TimeStamp time)
{
    constexpr double kClockError = 1; // s that the clock of another computer may be off before we stop trusting it
    // The time of a position is only worth something if both clocks agree. If not, take the time when it got here.
    auto config = reckoner.getConfig();
    config.useCommitTimeAsOrigin = std::abs((time - platform.asObject().getLastCommitTime()).toSeconds()) < kClockError;
    reckoner.setConfig(config);
    return reckoner.geodeticSituation(time);
}

// Whether it has said where it is. A platform without a position is at the centre of the earth.
inline bool isSomewhere(const sen::util::GeodeticSituation& now)
{
    const auto& at = now.worldLocation;
    const auto& v = now.velocityVector;
    const double sum = double(at.latitude) + double(at.longitude) + double(at.altitude) + double(v.x) + double(v.y) + double(v.z);
    return std::isfinite(sum) && double(at.altitude) > -20000;
}

} // namespace talos
