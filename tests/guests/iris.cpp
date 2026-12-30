#include "stl/guests/guests.stl.h"

#include "ig_interface/airports.stl.h"
#include "ig_interface/request_manager.stl.h"
#include "iris/buildings.stl.h"
#include "iris/feedback.stl.h"
#include "iris/iris.stl.h"
#include "iris/streaming.stl.h"
#include "iris/view.stl.h"

#include "sen/kernel/component_api.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <map>
#include <memory>

namespace guests {

namespace {

class Control final : public iris::IrisControlBase {
    SEN_NOCOPY_NOMOVE(Control)

public:
    explicit Control(const std::string& bus) : IrisControlBase("control", bus, "", "", "1.5")
    {
        setNextLightGroups({"airport/SVQ/09-27/edge", "airport/SVQ/09-27/papi", "airport/SVQ/apron", "city/street_lamps", "city/windows", "obstruction"});
    }
    ~Control() override = default;

protected:
    iris::MaybeError addNewQueryImpl(const std::string&) override { return std::string("not here"); }
    iris::MaybeError removeQueryImpl(const std::string&) override { return std::string("not here"); }
    iris::MaybeError createEntityExtensionImpl(const std::string&, const std::string&) override { return std::string("not here"); }
    iris::MaybeError deleteEntityExtensionImpl(const std::string&, const std::string&) override { return std::string("not here"); }

    // The lights only remember what they were told, as those of Iris do.
    iris::MaybeError setLightGroupImpl(const std::string& group, iris::Fraction level) override
    {
        if (group.empty()) return std::string("The group has no name");
        remove(levels_, [&](const auto& l) { return l.group == group; });
        levels_.push_back({group, level});
        setNextLightGroupLevels(levels_);
        return {};
    }
    iris::MaybeError resetLightGroupsImpl() override
    {
        levels_.clear();
        setNextLightGroupLevels(levels_);
        return {};
    }
    iris::MaybeError setLightAreaImpl(const iris::LightArea& area) override
    {
        const bool there = remove(areas_, [&](const auto& a) { return a.name == area.name; });
        if (!there && areas_.size() >= 16) return std::string("There are 16 light areas already");
        areas_.push_back(area);
        setNextLightAreas(areas_);
        return {};
    }
    iris::MaybeError removeLightAreaImpl(const std::string& name) override
    {
        if (!remove(areas_, [&](const auto& a) { return a.name == name; })) return "There is no light area '" + name + "'";
        setNextLightAreas(areas_);
        return {};
    }

private:
    template <typename List, typename Test>
    static bool remove(List& list, const Test& test)
    {
        const auto end = std::remove_if(list.begin(), list.end(), test);
        const bool found = end != list.end();
        list.erase(end, list.end());
        return found;
    }

    iris::LightGroupLevels levels_;
    iris::LightAreas areas_;
};

// Two buildings, far larger than real ones so that they are easy to hit: a tower around 47.20 N 11.30 E, and one 4 km to the east of it
// that cannot be damaged.
class Buildings final : public iris::BuildingManagerBase {
    SEN_NOCOPY_NOMOVE(Buildings)

public:
    Buildings() : BuildingManagerBase("buildings")
    {
        using State = iris::BuildingState;
        all_ = {make("w1", "Torre de Prueba", 11.30, 9, 1926, {State::intact, State::damaged, State::collapsed}), make("w2", "", 11.353, 0, 0, {State::intact})};
        setNextBuildingCount(2);
        setNextDetonationDamage(true);
    }
    ~Buildings() override = default;

protected:
    iris::MaybeBuildingInfo getBuildingImpl(const std::string& ref) override
    {
        for (const auto& b : all_)
            if (b.ref == ref) return b;
        return {};
    }
    iris::MaybeBuildingInfo getBuildingAtImpl(const iris::GeodeticPosition& at) override
    {
        for (const auto& b : all_)
            if (std::hypot((b.position.lat.get() - at.lat.get()) * 111200, (b.position.lon.get() - at.lon.get()) * 75600) < 1000) return b;
        return {};
    }
    iris::MaybeBuildingInfo getBuildingOnLineImpl(const iris::GeodeticPosition&, const iris::GeodeticPosition&) override { return {}; }
    iris::BuildingList getBuildingsNearImpl(const iris::GeodeticPosition&, iris::DistanceM) override { return all_; }
    iris::MaybeError setBuildingStateImpl(const std::string& ref, const iris::BuildingState& state) override
    {
        for (auto& b : all_) {
            if (b.ref != ref) continue;
            if (std::find(b.availableStates.begin(), b.availableStates.end(), state) == b.availableStates.end()) return std::string("it has no such state");
            const auto previous = b.state;
            b.state = state;
            tell();
            if (previous != state) buildingChanged(ref, state, previous);
            return {};
        }
        return "there is no building " + ref;
    }
    void resetBuildingsImpl() override
    {
        for (const auto& b : iris::BuildingList(all_)) setBuildingStateImpl(b.ref, iris::BuildingState::intact);
    }

private:
    static iris::BuildingInfo make(const char* ref, const char* name, double lon, u32 levels, u32 year, const iris::BuildingStates& states)
    {
        iris::BuildingInfo b;
        b.ref = ref, b.name = name, b.district = "test", b.use = "1_residential";
        b.position.lat = 47.20, b.position.lon = lon, b.position.alt = 600;
        b.height = 31, b.levels = levels, b.yearBuilt = year, b.availableStates = states;
        return b;
    }
    void tell()
    {
        iris::ChangedBuildings changed;
        for (const auto& b : all_)
            if (b.state != iris::BuildingState::intact) changed.push_back({b.ref, b.state});
        setNextChangedBuildings(changed);
    }

    iris::BuildingList all_;
};

// Hills around a mountain of 4000 m, 12 km to the east of 47.10 N 11.20 E, where viper1 begins. Nothing is loaded far away from there.
class Requests final : public ig_interface::RequestManagerBase {
    SEN_NOCOPY_NOMOVE(Requests)

public:
    explicit Requests(const std::string& bus) : RequestManagerBase("request_manager", bus) {}
    ~Requests() override = default;

    u32 answered = 0;

protected:
    ig_interface::HatHotResponseBody requestHatHotImpl(const ig_interface::HatHotRequest& request) override
    {
        ig_interface::HatHotResponseBody body;
        const auto* point = std::get_if<ig_interface::GeodeticHatHotRequest>(&request);
        ++answered;
        if (!point) return body;
        const double north = (point->source.lat.get() - 47.10) * 111200, east = (point->source.lon.get() - 11.20) * 75700;
        const double away = std::hypot(north, east - 12000);
        body.valid = away < 100000;
        if (body.valid) body.hot = 600 + 100 * std::sin(north / 900) + 3400 * std::exp(-std::pow(away / 5000, 2));
        return body;
    }
    ig_interface::LineOfSightResponseList requestSegmentLineOfSightImpl(const ig_interface::RequestPosition&, const ig_interface::RequestPosition&,
                                                                        const ig_interface::MaterialMask&, const ig_interface::CoordinateSystemType&) override { return {}; }
    ig_interface::LineOfSightResponseList requestVectorLineOfSightImpl(const ig_interface::RequestPosition&, ig_interface::AzimuthDeg, ig_interface::ElevationDeg,
                                                                       ig_interface::RangeM, ig_interface::RangeM, const ig_interface::MaterialMask&,
                                                                       const ig_interface::CoordinateSystemType&) override { return {}; }
};

// Seville, 100 m higher than it is, and an airfield of its own that nobody else knows. Each answer has the ground at its latest height.
class Airports final : public ig_interface::AirportManagerBase {
    SEN_NOCOPY_NOMOVE(Airports)

public:
    Airports() : AirportManagerBase("airport_manager", 2, "a stand-in") {}
    ~Airports() override = default;

protected:
    ig_interface::MaybeAirport getAirportImpl(const std::string& code) override
    {
        if (code == "LEZL" || code == "SVQ") return airport("LEZL", "09", "27", {37.4179, -5.91208}, {37.417999, -5.8741}, 130);
        if (code == "ZZTEST") return airport(code, "18", "36", {37.62, -5.90}, {37.60, -5.90}, 210);
        return {};
    }
    ig_interface::AirportSummaryList findAirportsImpl(const ig_interface::AirportQuery&) override { return {}; }
    ig_interface::MaybeAirportStart getTakeOffStartImpl(const std::string&, const std::string&, ig_interface::RunwayMeters) override { return {}; }
    ig_interface::MaybeAirportStart getApproachStartImpl(const std::string&, const std::string&, ig_interface::RunwayMeters, ig_interface::GlideAngleDeg) override { return {}; }

private:
    static ig_interface::Airport airport(const std::string& code, const char* one, const char* other, std::array<double, 2> from, std::array<double, 2> to, double height)
    {
        ig_interface::Runway r;
        const auto direction = [&](const char* name, std::array<double, 2> at) {
            ig_interface::RunwayDirection d;
            d.name = name;
            d.start.lat = at[0], d.start.lon = at[1], d.start.alt = height;
            return d;
        };
        r.first = direction(one, from);
        r.second = direction(other, to);
        r.width = 45;
        r.paved = r.measured = true;
        for (int i = 0; i <= 20; ++i) r.profile.push_back(height);
        ig_interface::Airport a;
        a.code = a.name = code;
        a.position = r.first.start;
        a.runways.push_back(r);
        return a;
    }
};

class Feedback final : public iris::ViewFeedbackBase {
    SEN_NOCOPY_NOMOVE(Feedback)

public:
    explicit Feedback(const std::string& view) : ViewFeedbackBase(view + "_feedback", view) {}
    ~Feedback() override = default;
};

// Keeps what it is told, like Iris. Nothing is sent: the test does that itself.
class Stream final : public iris::VideoStreamBase {
    SEN_NOCOPY_NOMOVE(Stream)

public:
    explicit Stream(const std::string& source) : VideoStreamBase("stream_" + source, source) { setNextUrl("srt://0.0.0.0:9000?mode=listener"); }
    ~Stream() override = default;
};

} // namespace

class IrisStandInImpl final : public IrisStandInBase {
    SEN_NOCOPY_NOMOVE(IrisStandInImpl)

public:
    using IrisStandInBase::IrisStandInBase;
    ~IrisStandInImpl() override = default;

    void registered(sen::kernel::RegistrationApi& api) override
    {
        bus_ = api.getSource(getPublishBus());
        control_ = std::make_shared<Control>(getPublishBus());
        bus_->add(control_);
        requests_ = std::make_shared<Requests>(getPublishBus());
        bus_->add(requests_);
        airports_ = std::make_shared<Airports>();
        bus_->add(airports_);
        buildings_ = std::make_shared<Buildings>();
        bus_->add(buildings_);
        for (const char* source : {"free", "window"}) addStream(source);
        views_ = api.selectAllFrom<iris::BaseViewInterface>(getViewBus());
        sensors_ = api.selectAllFrom<iris::BaseSensorInterface>(getViewBus());
    }

    void update(sen::kernel::RunApi& /*api*/) override
    {
        setNextQuestions(requests_->answered);
        std::map<std::string, std::shared_ptr<Feedback>> now;
        iris::StringList names;
        for (const iris::BaseViewInterface* view : views_->list.getObjects()) {
            const std::string name = view->asObject().getName();
            const auto it = feedback_.find(name);
            const auto feedback = it == feedback_.end() ? std::make_shared<Feedback>(name) : it->second;
            answer(*view, *feedback);
            if (it == feedback_.end()) {
                bus_->add(feedback);
                addStream(name);
            } else {
                feedback_.erase(it);
            }
            now[name] = feedback;
            names.push_back(name);
        }
        for (const auto& [name, gone] : feedback_) {
            bus_->remove(gone);
            bus_->remove(streams_.at(name));
            streams_.erase(name);
        }
        feedback_ = std::move(now);
        control_->setNextAvailableCameras(names);
    }

protected:
    void sendImpl(const std::string& source, const std::string& url) override
    {
        streams_.at(source)->setNextUrl(url);
        streams_.at(source)->setNextEnabled(true);
    }

private:
    void addStream(const std::string& name)
    {
        streams_[name] = std::make_shared<Stream>(name);
        bus_->add(streams_[name]);
    }

    // The same words as Iris', and a gimbal that is always where it is told to be.
    void answer(const iris::BaseViewInterface& view, Feedback& feedback) const
    {
        const std::string& wanted = view.getSensorObject();
        const iris::BaseSensorInterface* sensor = nullptr;
        for (const iris::BaseSensorInterface* s : sensors_->list.getObjects())
            if (s->asObject().getName() == wanted) sensor = s;
        feedback.setNextStatus(wanted.empty() || sensor ? "" : "waiting for sensor '" + wanted + "'");

        const auto* gimbal = dynamic_cast<const iris::GimbalViewInterface*>(&view);
        if (!gimbal) return;
        iris::GimbalFeedback g;
        g.profile = gimbal->getProfile().empty() ? "Airborne turret (15 in)" : gimbal->getProfile();
        g.availableProfiles = {"Airborne turret (15 in)", "Only in this test"};
        g.configuration.panRateMaxDegS = 77;
        if (gimbal->getConfiguration()) g.configuration = *gimbal->getConfiguration();
        if (const auto* track = std::get_if<iris::GimbalTrack>(&gimbal->getFunction())) {
            g.target = track->entity;
            g.status.mode = iris::GimbalMode::track;
            g.status.trackState = iris::GimbalTrackState::tracking;
        } else if (const auto* angles = std::get_if<iris::GimbalAngles>(&gimbal->getFunction())) {
            g.status.mode = iris::GimbalMode::angles;
            g.status.panDeg = angles->pan;
            g.status.tiltDeg = angles->tilt;
        }
        const iris::GimbalJoystick& stick = gimbal->getJoystick();
        if (stick.x.get() != 0 || stick.y.get() != 0) g.status.mode = iris::GimbalMode::rate;
        g.status.panRateDegS = stick.x.get() * g.configuration.panRateMaxDegS.get();
        g.status.tiltRateDegS = stick.y.get() * g.configuration.tiltRateMaxDegS.get();
        feedback.setNextGimbal(g);
    }

    std::shared_ptr<sen::ObjectSource> bus_;
    std::shared_ptr<Control> control_;
    std::shared_ptr<Requests> requests_;
    std::shared_ptr<Airports> airports_;
    std::shared_ptr<Buildings> buildings_;
    std::shared_ptr<sen::Subscription<iris::BaseViewInterface>> views_;
    std::shared_ptr<sen::Subscription<iris::BaseSensorInterface>> sensors_;
    std::map<std::string, std::shared_ptr<Feedback>> feedback_;
    std::map<std::string, std::shared_ptr<Stream>> streams_;
};

SEN_EXPORT_CLASS(IrisStandInImpl)

} // namespace guests
