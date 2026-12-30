#include "stl/guests/guests.stl.h"

#include "ig_interface/airports.stl.h"
#include "ig_interface/request_manager.stl.h"
#include "iris/feedback.stl.h"
#include "iris/iris.stl.h"
#include "iris/streaming.stl.h"
#include "iris/view.stl.h"

#include "sen/kernel/component_api.h"

#include <array>
#include <cmath>
#include <map>
#include <memory>
#include <optional>

namespace guests {

namespace {

class Control final : public iris::IrisControlBase {
    SEN_NOCOPY_NOMOVE(Control)

public:
    explicit Control(const std::string& bus) : IrisControlBase("control", bus, "", "", "1.1") {}
    ~Control() override = default;

protected:
    iris::MaybeError addNewQueryImpl(const std::string&) override { return std::string("not here"); }
    iris::MaybeError removeQueryImpl(const std::string&) override { return std::string("not here"); }
    iris::MaybeError createEntityExtensionImpl(const std::string&, const std::string&) override { return std::string("not here"); }
    iris::MaybeError deleteEntityExtensionImpl(const std::string&, const std::string&) override { return std::string("not here"); }
};

// Hills around a mountain of 4000 m, 12 km to the east of 47.10 N 11.20 E, where viper1 begins. Nothing is loaded far away from there.
class Requests final : public ig_interface::RequestManagerBase {
    SEN_NOCOPY_NOMOVE(Requests)

public:
    explicit Requests(const std::string& bus) : RequestManagerBase("request_manager", bus) {}
    ~Requests() override = default;

    u32 answered = 0;

    static std::optional<double> groundAt(double latitude, double longitude)
    {
        const double north = (latitude - 47.10) * 111200, east = (longitude - 11.20) * 75700;
        const double away = std::hypot(north, east - 12000);
        if (away >= 100000) return {};
        return 600 + 100 * std::sin(north / 900) + 3400 * std::exp(-std::pow(away / 5000, 2));
    }

protected:
    ig_interface::HatHotResponseBody requestHatHotImpl(const ig_interface::HatHotRequest& request) override
    {
        ig_interface::HatHotResponseBody body;
        const auto* point = std::get_if<ig_interface::GeodeticHatHotRequest>(&request);
        ++answered;
        if (!point) return body;
        const std::optional<double> hot = groundAt(point->source.lat.get(), point->source.lon.get());
        body.valid = hot.has_value();
        if (hot) body.hot = *hot;
        return body;
    }
    ig_interface::LineOfSightResponseList requestSegmentLineOfSightImpl(const ig_interface::RequestPosition& source, const ig_interface::RequestPosition& destination,
                                                                        const ig_interface::MaterialMask& mask, const ig_interface::CoordinateSystemType&) override
    {
        const auto* from = std::get_if<ig_interface::GeodeticSituation>(&source);
        const auto* to = std::get_if<ig_interface::GeodeticSituation>(&destination);
        if (!from || !to) return {};
        ig_interface::LineOfSight line;
        line.visible = true;
        constexpr int kSteps = 200;
        for (int i = 0; i <= kSteps && mask.solidGround; ++i) {
            const auto between = [f = double(i) / kSteps](double a, double b) { return a + (b - a) * f; };
            const auto ground = groundAt(between(from->position.lat.get(), to->position.lat.get()), between(from->position.lon.get(), to->position.lon.get()));
            if (ground && *ground > between(from->position.alt.get(), to->position.alt.get())) line.visible = false;
        }
        return {line};
    }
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
        if (code == "LEZL") return airport(code, "09", "27", {37.4179, -5.91208}, {37.417999, -5.8741}, 130);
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
    std::shared_ptr<sen::Subscription<iris::BaseViewInterface>> views_;
    std::shared_ptr<sen::Subscription<iris::BaseSensorInterface>> sensors_;
    std::map<std::string, std::shared_ptr<Feedback>> feedback_;
    std::map<std::string, std::shared_ptr<Stream>> streams_;
};

SEN_EXPORT_CLASS(IrisStandInImpl)

} // namespace guests
