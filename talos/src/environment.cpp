#include "environment.h"

#include "flight/math.h"

#include "ig_interface/celestial_sphere.stl.h"
#include "netn/netn-metoc.xml.h"

#include "sen/core/base/timestamp.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <iomanip>
#include <random>
#include <sstream>
#include <stdexcept>

namespace talos {

namespace {

constexpr std::size_t kMostLayers = 3; // that Iris draws
constexpr double kTellEvery = 1; // s

// Classes of others that are published here. All they do is hold their values.
template <typename Base>
class Published final : public Base {
    SEN_NOCOPY_NOMOVE(Published)

public:
    using Base::Base;
    ~Published() override = default;
};

// A random UUID, version 4.
netn::UUID makeId()
{
    static std::mt19937 random {std::random_device {}()};
    netn::UUID id;
    for (int i = 0; i < 16; ++i) id.push_back(static_cast<std::uint8_t>(random()));
    id[6] = static_cast<std::uint8_t>((id[6] & 0x0f) | 0x40);
    id[8] = static_cast<std::uint8_t>((id[8] & 0x3f) | 0x80);
    return id;
}

template <typename T>
std::shared_ptr<Published<T>> make(const std::string& name, const netn::UUID& service)
{
    return std::make_shared<Published<T>>(name, makeId(), hla::MaybeString {}, service, netn::MaybeGeoReferenceVariant {});
}

float metres(double feet) { return static_cast<float>(feet * flight::kFoot); }

netn::CloudTypeEnum32 typeOf(CloudKind kind)
{
    switch (kind) {
    case CloudKind::cumulus: return netn::CloudTypeEnum32::cumulus;
    case CloudKind::stratocumulus: return netn::CloudTypeEnum32::stratocumulus;
    case CloudKind::stratus: return netn::CloudTypeEnum32::stratus;
    case CloudKind::cirrus: return netn::CloudTypeEnum32::cirrus;
    }
    return netn::CloudTypeEnum32::unknown;
}

netn::PrecipitationTypeEnum32 typeOf(Precipitation precipitation)
{
    switch (precipitation) {
    case Precipitation::none: return netn::PrecipitationTypeEnum32::noPrecipitation;
    case Precipitation::rain: return netn::PrecipitationTypeEnum32::rain;
    case Precipitation::snow: return netn::PrecipitationTypeEnum32::snow;
    case Precipitation::hail: return netn::PrecipitationTypeEnum32::hail;
    }
    return netn::PrecipitationTypeEnum32::noPrecipitation;
}

// The state of a sea that this wind has blown over for a while: the Douglas degree that goes with its force on the scale of Beaufort.
int seaOf(double windKt)
{
    constexpr std::array<double, 9> upTo {1, 4, 7, 11, 17, 22, 28, 41, 56}; // kt, for 0 to 8
    return static_cast<int>(std::upper_bound(upTo.begin(), upTo.end(), windKt) - upTo.begin());
}

double now() { return std::chrono::duration<double>(std::chrono::system_clock::now().time_since_epoch()).count(); }

// Days since the beginning of 1970, by Howard Hinnant's days_from_civil, as C++17 has no function for UTC.
long daysOf(int year, int month, int day)
{
    year -= month <= 2;
    const long era = year / 400;
    const long ofEra = year - era * 400;
    const long ofYear = (153 * (month + (month > 2 ? -3 : 9)) + 2) / 5 + day - 1;
    return era * 146097 + ofEra * 365 + ofEra / 4 - ofEra / 100 + ofYear - 719468;
}

double secondsOf(const std::string& text)
{
    if (text.empty()) return now();
    std::tm t {};
    std::istringstream in(text);
    in >> std::get_time(&t, "%Y-%m-%dT%H:%M:%S");
    const bool read = !in.fail();
    std::string rest;
    in >> rest;
    const double seconds = 86400.0 * static_cast<double>(daysOf(t.tm_year + 1900, t.tm_mon + 1, t.tm_mday)) + 3600.0 * t.tm_hour + 60.0 * t.tm_min + t.tm_sec;
    if (!read || !(rest.empty() || rest == "Z") || seconds < kEarliest || seconds > kLatest)
        throw std::runtime_error("startTime has to be a date and time such as 2026-06-21T10:00:00, or empty, not '" + text + "'");
    return seconds;
}

} // namespace

std::string whatIsWrong(const Weather& weather)
{
    const auto within = [](double value, double least, double most) { return value >= least && value <= most; }; // not for NaN
    if (!within(weather.windKt, 0, 150)) return "the wind can be between 0 and 150 kt";
    if (!within(weather.turbulence, 0, 7)) return "turbulence goes from 0 to 7";
    if (!std::isfinite(weather.windFromDeg)) return "that is not a wind direction";
    if (weather.clouds.size() > kMostLayers) return "there can be three layers of clouds";
    int sheets = 0;
    for (const CloudLayer& c : weather.clouds) {
        if (!within(c.coverPercent, 0, 100)) return "clouds cover between 0 and 100 percent of the sky";
        if (!within(c.baseFt, 0, 60000) || !within(c.topFt, 0, 60000) || c.topFt <= c.baseFt) return "clouds need a base and a higher top, up to 60000 ft";
        sheets += c.kind == CloudKind::cirrus;
    }
    if (sheets > 1) return "there can be one layer of cirrus";
    if (!within(weather.precipitationMmH, 0, 100)) return "rain, snow and hail go from 0 to 100 mm an hour";
    if (!within(weather.visibilityKm, 0, 100) || (weather.visibilityKm > 0 && weather.visibilityKm < 0.1)) return "the visibility goes from 0.1 to 100 km, or 0 for clear air";
    if (!within(weather.fogTopFt, 0, 20000)) return "the top of the fog can be up to 20000 ft, or 0 for no fog";
    if (!within(weather.fogVisibilityM, 10, 10000)) return "one can see between 10 and 10000 m in the fog";
    if (!within(weather.seaState, -1, 9)) return "the state of the sea goes from 0 to 9, or -1 for the one that goes with the wind";
    return {};
}

struct Environment::Objects {
    netn::UUID id = makeId();
    std::shared_ptr<Published<netn::ServiceBase<>>> service = std::make_shared<Published<netn::ServiceBase<>>>(
        "talos_metoc", id, hla::MaybeString {"TALOS"}, netn::WeatherModelTypeEnum32::simulated);
    std::shared_ptr<Published<netn::WeatherBase<>>> weather = make<netn::WeatherBase<>>("talos_weather", id);
    std::shared_ptr<Published<netn::WaterSurfaceBase<>>> sea = make<netn::WaterSurfaceBase<>>("talos_sea", id);
    std::shared_ptr<Published<netn::TroposphereLayerBase<>>> fog = make<netn::TroposphereLayerBase<>>("talos_fog", id);
    std::array<std::shared_ptr<Published<netn::TroposphereLayerBase<>>>, kMostLayers> clouds {
        make<netn::TroposphereLayerBase<>>("talos_clouds_1", id), make<netn::TroposphereLayerBase<>>("talos_clouds_2", id),
        make<netn::TroposphereLayerBase<>>("talos_clouds_3", id)};
    std::shared_ptr<Published<ig_interface::CelestialSphereBase>> sky = std::make_shared<Published<ig_interface::CelestialSphereBase>>("talos_time");

    template <typename Do>
    void each(const Do& work)
    {
        work(service);
        work(weather);
        work(sea);
        work(fog);
        for (const auto& layer : clouds) work(layer);
        work(sky);
    }
};

Environment::Environment(std::shared_ptr<sen::ObjectSource> bus, const std::string& start)
    : bus_(std::move(bus)), objects_(std::make_unique<Objects>()), time_ {secondsOf(start), false}
{
    show({});
    tellTime();
    objects_->each([this](const auto& object) { bus_->add(object); });
}

Environment::~Environment() = default;

void Environment::show(const Weather& weather)
{
    netn::WindStruct wind;
    wind.direction = static_cast<float>(std::fmod(std::fmod(weather.windFromDeg, 360) + 360, 360));
    wind.horizontalSpeed = static_cast<float>(weather.windKt * flight::kKnot);

    netn::PrecipitationStruct precipitation;
    precipitation.type = typeOf(weather.precipitation);
    precipitation.intensity = weather.precipitation == Precipitation::none ? 0 : static_cast<float>(weather.precipitationMmH);

    objects_->weather->setNextWind(wind);
    objects_->weather->setNextPrecipitation(precipitation);
    if (weather.visibilityKm > 0) objects_->weather->setNextVisibilityRange(static_cast<float>(weather.visibilityKm * 1000));
    else objects_->weather->setNextVisibilityRange({});

    // The sea has no weather of its own, only its state.
    const int sea = weather.seaState < 0 ? seaOf(weather.windKt) : weather.seaState;
    objects_->sea->setNextSeaState(static_cast<netn::SeaStateEnum16>(sea));

    const bool foggy = weather.fogTopFt > 0;
    objects_->fog->setNextLayer(netn::LayerStruct {0, metres(weather.fogTopFt)});
    objects_->fog->setNextHaze(netn::HazeStruct {foggy ? netn::HazeTypeEnum32::fog : netn::HazeTypeEnum32::none, 0});
    if (foggy) objects_->fog->setNextVisibilityRange(static_cast<float>(weather.fogVisibilityM));
    else objects_->fog->setNextVisibilityRange({});

    for (std::size_t i = 0; i < kMostLayers; ++i) {
        netn::CloudStruct cloud; // none
        cloud.type = netn::CloudTypeEnum32::noCloud;
        netn::LayerStruct layer;
        if (i < weather.clouds.size()) {
            const CloudLayer& c = weather.clouds[i];
            cloud.type = typeOf(c.kind);
            cloud.coverage = static_cast<float>(c.coverPercent);
            layer = {metres(c.baseFt), metres(c.topFt - c.baseFt)};
        }
        objects_->clouds[i]->setNextCloud(cloud);
        objects_->clouds[i]->setNextLayer(layer);
    }
}

void Environment::setTime(const DayTime& time)
{
    time_ = time;
    tellTime();
}

bool Environment::advance(double seconds)
{
    if (time_.frozen) return false;
    time_.unixSeconds = std::min(time_.unixSeconds + seconds, kLatest);
    sinceTold_ += seconds;
    if (sinceTold_ < kTellEvery) return false;
    tellTime();
    return true;
}

void Environment::tellTime()
{
    sinceTold_ = 0;
    objects_->sky->setNextCurrentTime(sen::TimeStamp(std::chrono::nanoseconds(std::llround(time_.unixSeconds * 1e9))));
    objects_->sky->setNextFrozen(time_.frozen);
}

} // namespace talos
