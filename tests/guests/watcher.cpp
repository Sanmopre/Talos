#include "stl/guests/guests.stl.h"

#include "rpr/rpr-physical_v2.0.xml.h"

#include "sen/kernel/component_api.h"
#include "sen/util/dr/dead_reckoner.h"

#include <cmath>
#include <map>
#include <memory>

namespace guests {

namespace {

using Reckoner = sen::util::DeadReckoner<rpr::PlatformInterface>;

struct Offset {
    double x = 0, y = 0, z = 0;
    double length() const { return std::sqrt(x * x + y * y + z * z); }
};
Offset operator-(const Offset& a, const Offset& b) { return {a.x - b.x, a.y - b.y, a.z - b.z}; }

Offset placeOf(const sen::util::Situation& s) { return {s.worldLocation.x.get(), s.worldLocation.y.get(), s.worldLocation.z.get()}; }

// Two receivers for one platform.
struct Watched {
    explicit Watched(const rpr::PlatformInterface& platform) : shown(platform, likeIris()), real(platform, exact()) {}

    // Iris extrapolates from the moment that it notices a new position, and smooths.
    static sen::util::DrConfig likeIris()
    {
        sen::util::DrConfig config;
        config.useCommitTimeAsOrigin = false;
        return config;
    }
    static sen::util::DrConfig exact()
    {
        sen::util::DrConfig config;
        config.smoothing = false;
        return config;
    }

    Reckoner shown, real;
};

} // namespace

class FormationWatcherImpl final : public FormationWatcherBase {
    SEN_NOCOPY_NOMOVE(FormationWatcherImpl)

public:
    using FormationWatcherBase::FormationWatcherBase;
    ~FormationWatcherImpl() override = default;

    void registered(sen::kernel::RegistrationApi& api) override { platforms_ = api.selectAllFrom<rpr::PlatformInterface>(getPlatformBus()); }

    void update(sen::kernel::RunApi& api) override
    {
        Watched *leader = nullptr, *wingman = nullptr;
        std::map<const rpr::PlatformInterface*, std::shared_ptr<Watched>> now;
        for (const rpr::PlatformInterface* platform : platforms_->list.getObjects()) {
            const std::string name = platform->asObject().getName();
            if (name != getLeader() && name != getWingman()) continue;
            const auto it = watched_.find(platform);
            const auto watched = it == watched_.end() ? std::make_shared<Watched>(*platform) : it->second;
            now[platform] = watched;
            (name == getLeader() ? leader : wingman) = watched.get();
        }
        watched_ = std::move(now);
        if (!leader || !wingman) return;

        const sen::TimeStamp time = api.getTime();
        const Offset leaderShown = placeOf(leader->shown.situation(time)), leaderReal = placeOf(leader->real.situation(time));
        const Offset shown = placeOf(wingman->shown.situation(time)) - leaderShown, real = placeOf(wingman->real.situation(time)) - leaderReal;
        Sight sight;
        sight.frame = ++frames_;
        sight.apartM = real.length();
        sight.offM = (shown - real).length();
        sight.lateM = (leaderShown - leaderReal).length();
        setNextSight(sight);
    }

private:
    std::shared_ptr<sen::Subscription<rpr::PlatformInterface>> platforms_;
    std::map<const rpr::PlatformInterface*, std::shared_ptr<Watched>> watched_;
    u32 frames_ = 0;
};

SEN_EXPORT_CLASS(FormationWatcherImpl)

} // namespace guests
