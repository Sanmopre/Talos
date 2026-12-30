#include "camera_sight.h"

#include "convert.h"
#include "platform.h"

#include <algorithm>
#include <cmath>
#include <optional>
#include <variant>
#include <vector>

namespace talos {

namespace {

constexpr double kEvery = 1;        // s
constexpr double kFarthest = 30000; // m, of somebody whom nobody told the camera to follow
constexpr std::size_t kMost = 6;    // of those, for each camera
constexpr double kUsualFov = 60;    // degrees from side to side, if nobody knows
constexpr double kMast = 5;         // m, how high above their position vehicles and ships are looked at

using flight::GeoPoint;
using flight::Vec3;

// A direction in the axes of a body (forward, right, down) that is turned like this, in NED.
Vec3 turned(const Vec3& v, double yaw, double pitch, double roll)
{
    const double cy = std::cos(yaw), sy = std::sin(yaw), cp = std::cos(pitch), sp = std::sin(pitch), cr = std::cos(roll), sr = std::sin(roll);
    const Vec3 a{v.x, cr * v.y - sr * v.z, sr * v.y + cr * v.z};
    const Vec3 b{cp * a.x + sp * a.z, a.y, -sp * a.x + cp * a.z};
    return {cy * b.x - sy * b.y, sy * b.x + cy * b.y, b.z};
}

double widthOf(const Camera& camera, const SensorList& sensors)
{
    if (camera.fov) return double(camera.fov->right.get()) - double(camera.fov->left.get());
    for (const Sensor& sensor : sensors)
        if (const auto* eo = std::get_if<ElectroOptic>(&sensor.kind); eo && sensor.name == camera.sensorObject && eo->horizontalFovDeg.get() > 0) return double(eo->horizontalFovDeg.get());
    return kUsualFov;
}

} // namespace

class SeenPlatform {
public:
    explicit SeenPlatform(const std::shared_ptr<sen::Object>& object)
        : name(object->getName()), surface_(!object->getClass()->isSameOrInheritsFrom(std::string("rpr.Aircraft"))), platform_(object), reckoner_(platform_)
    {
    }
    SEN_NOCOPY_NOMOVE(SeenPlatform)
    ~SeenPlatform() = default;

    void update(sen::TimeStamp time)
    {
        const auto now = situationOf(reckoner_, platform_, time);
        const auto& o = now.orientation;
        there = isSomewhere(now);
        position = {double(now.worldLocation.latitude), double(now.worldLocation.longitude), double(now.worldLocation.altitude)};
        top = position;
        if (surface_) top.alt += kMast;
        yaw = double(o.psi), pitch = double(o.theta), roll = double(o.phi);
        if (!std::isfinite(yaw + pitch + roll)) yaw = pitch = roll = 0;
    }

    const std::string name;
    bool there = false;
    GeoPoint position, top;
    double yaw = 0, pitch = 0, roll = 0;

private:
    bool surface_;
    Platform platform_;
    Reckoner reckoner_;
};

CameraWatch::CameraWatch(sen::kernel::KernelApi& api, sen::NativeObject& owner, const std::string& platformBus, const std::string& irisBus, double perSecond)
    : platforms_(api.selectFrom<sen::Object>(platformBus, "SELECT rpr.Platform FROM " + platformBus)),
      feedback_(api.selectAllFrom<iris::ViewFeedbackInterface>(irisBus)),
      iris_(api, owner, sight_, irisBus, perSecond)
{
}

CameraWatch::~CameraWatch() = default;

std::optional<CameraSightList> CameraWatch::update(sen::TimeStamp now, double seconds, const CameraList& cameras, const SensorList& sensors)
{
    sight_.advance(seconds);
    iris_.update(seconds);
    if ((untilNext_ -= seconds) > 0) return {};
    untilNext_ = kEvery;

    std::map<std::string, const SeenPlatform*> byName;
    if (cameras.empty()) seen_.clear();
    else {
        std::map<const sen::Object*, std::unique_ptr<SeenPlatform>> here;
        for (const auto& object : platforms_->list.getUntypedObjects()) {
            auto& platform = here[object.get()];
            if (const auto it = seen_.find(object.get()); it != seen_.end()) platform = std::move(it->second);
            else platform = std::make_unique<SeenPlatform>(object);
            platform->update(now);
            if (platform->there) byName[platform->name] = platform.get();
        }
        seen_ = std::move(here);
    }
    const auto find = [&](const std::string& name) {
        const auto it = byName.find(name);
        return it == byName.end() ? nullptr : it->second;
    };

    CameraSightList list;
    for (const Camera& camera : cameras) {
        // Where the camera is and where it looks.
        std::string carrier, followed;
        GeoPoint eye;
        std::optional<Vec3> look;
        if (const auto* free = std::get_if<FreeCamera>(&camera.kind)) {
            eye = {double(free->position.lat.get()), double(free->position.lon.get()), double(free->position.alt.get())};
            look = turned({1, 0, 0}, toRadians(free->orientation.yaw.get()), toRadians(free->orientation.pitch.get()), 0);
        } else {
            const auto* attached = std::get_if<AttachedCamera>(&camera.kind);
            const auto* gimbal = std::get_if<GimbalCamera>(&camera.kind);
            carrier = attached ? attached->entity : gimbal->entity;
            const SeenPlatform* on = find(carrier);
            if (!on) continue;
            const iris::CartesianPosition& seat = attached ? attached->situation.position : gimbal->position;
            eye = flight::moved(on->position, turned({seat.x.get(), seat.y.get(), -seat.z.get()}, on->yaw, on->pitch, on->roll));
            if (attached) {
                const auto& o = attached->situation.orientation;
                look = turned(turned({1, 0, 0}, toRadians(o.yaw.get()), toRadians(o.pitch.get()), 0), on->yaw, on->pitch, on->roll);
            } else {
                if (const auto* track = std::get_if<iris::GimbalTrack>(&gimbal->function)) followed = track->entity;
                for (const auto* f : feedback_->list.getObjects())
                    if (f->getView() == camera.name && f->getGimbal())
                        look = turned({1, 0, 0}, toRadians(f->getGimbal()->status.azimuthDeg.get()), toRadians(f->getGimbal()->status.elevationDeg.get()), 0);
            }
        }

        struct Candidate { double range; const SeenPlatform* platform; };
        std::vector<Candidate> candidates;
        const SeenPlatform* target = find(followed);
        const double narrowest = std::cos(toRadians(flight::clamp(0.5 * widthOf(camera, sensors), 0, 90)));
        for (const auto& [name, platform] : byName) {
            if (name == carrier || platform == target || !look) continue;
            const Vec3 way = flight::offsetNed(eye, platform->top);
            const double range = norm(way);
            if (range > 1 && range < kFarthest && dot(way, *look) >= narrowest * range) candidates.push_back({range, platform});
        }
        std::sort(candidates.begin(), candidates.end(), [](const Candidate& a, const Candidate& b) { return a.range < b.range; });
        candidates.resize(std::min(candidates.size(), kMost));
        if (target) candidates.insert(candidates.begin(), {flight::distance(eye, target->top), target});

        for (const Candidate& c : candidates) {
            // An aircraft may have the same name as a camera, but never this one.
            const std::string self = "/" + camera.name;
            sight_.need(self, eye, c.platform->name, c.platform->top, kEvery);
            list.push_back({camera.name, c.platform->name, c.platform == target, sight_.clear(self, c.platform->name), std::round(c.range / 100) / 10});
        }
    }
    return list;
}

} // namespace talos
