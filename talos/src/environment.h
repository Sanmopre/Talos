#pragma once

#include "stl/talos/talos.stl.h"

#include "sen/core/obj/object_source.h"

#include <array>
#include <map>
#include <memory>
#include <string>

namespace talos {

// The dates that can be set, from 1950 to 2100, in seconds since the beginning of 1970.
constexpr double kEarliest = -631152000, kLatest = 4102444800;

// Why this cannot be the weather, or nothing.
std::string whatIsWrong(const Weather& weather);
std::string whatIsWrong(const LocalWeather& place);

// The weather as the objects of NETN-METOC, and the time as the ig_interface.CelestialSphere of Iris. They are always there, also
// for clear skies, so that whoever shows them knows that there are no clouds and no fog.
class Environment {
public:
    // `start` is a date and time in UTC, or empty for the clock of this computer. Throws if it is neither.
    Environment(std::shared_ptr<sen::ObjectSource> bus, const std::string& start);
    ~Environment();
    SEN_NOCOPY_NOMOVE(Environment)

    void show(const Weather& weather);
    // The places with a weather of their own, all of them: objects of the same kinds with a geoReference.
    void show(const LocalWeatherList& places);

    void setTime(const DayTime& time);
    const DayTime& time() const { return time_; }
    // Lets the time run. Returns whether it was told again, which happens once a second.
    bool advance(double seconds);

private:
    struct Objects;
    struct Place;

    void tellTime();

    std::shared_ptr<sen::ObjectSource> bus_;
    std::unique_ptr<Objects> objects_;
    std::map<std::string, Place> places_;
    int placesMade_ = 0;
    DayTime time_;
    double sinceTold_ = 0;
};

} // namespace talos
