#include "stl/talos/videos.stl.h"

#include "video_server.h"

#include "iris/streaming.stl.h"

#include "sen/core/obj/subscription.h"
#include "sen/kernel/component_api.h"

#include <algorithm>
#include <map>
#include <memory>
#include <optional>
#include <spdlog/logger.h>
#include <stdexcept>
#include <string>
#include <utility>

namespace talos {

namespace {

constexpr double kAskAgain = 2;  // s without an effect before Iris is asked for the same again
constexpr double kAbandoned = 10; // s that Iris sends to a TALOS that is not there, until this one stops it
constexpr const char* kOurs = "for=talos"; // in every address that a TALOS has given to Iris

bool isOurs(const std::string& url) { return url.find(kOurs) != std::string::npos; }

} // namespace

class VideoManagerImpl final : public VideoManagerBase {
    SEN_NOCOPY_NOMOVE(VideoManagerImpl)

public:
    using VideoManagerBase::VideoManagerBase;
    ~VideoManagerImpl() override = default;

    void registered(sen::kernel::RegistrationApi& api) override
    {
        log_ = api.getOrCreateLogger("talos");
        streams_ = api.selectAllFrom<iris::VideoStreamInterface>(getIrisBus());
        if (!getPagePort()) return;
        try {
            server_ = std::make_unique<VideoServer>(VideoServer::Settings{getListenAddress(), getPagePort(), getIrisAddress(), getFirstIrisPort()});
            setNextPort(server_->port());
        } catch (const std::runtime_error& error) {
            log_->error("no video from Iris: {}", error.what());
        }
    }

    void update(sen::kernel::RunApi& api) override
    {
        if (!server_) return;
        now_ = api.getTime();
        std::map<std::string, iris::VideoStreamInterface*> there;
        for (iris::VideoStreamInterface* stream : streams_->list.getObjects()) there[stream->getSource()] = stream;
        tellSources(there);

        const auto wanted = server_->wanted();
        for (const VideoServer::Wanted& one : wanted) {
            const auto it = there.find(one.source);
            if (it != there.end()) server_->tell(one.source, receive(*it->second, one));
            else server_->tell(one.source, there.empty() ? "Waiting for Iris" : "Iris does not show " + one.source);
        }
        for (auto it = taken_.begin(); it != taken_.end();) {
            const auto stream = there.find(it->first);
            const bool watched = std::any_of(wanted.begin(), wanted.end(), [&](const auto& one) { return one.source == it->first; });
            if (stream == there.end() || (!watched && giveBack(*stream->second, it->second))) it = taken_.erase(it);
            else ++it;
        }
        stopLeftOvers(there);
    }

private:
    // A stream of Iris that sends to us, and how it was before.
    struct Taken {
        std::string url;
        iris::VideoCodec codec;
        iris::VideoQuality quality;
        std::optional<sen::TimeStamp> asked;
        bool set = false; // the settings have arrived
    };

    bool mayAsk(Taken& taken) const
    {
        if (taken.asked && (now_ - *taken.asked).toSeconds() < kAskAgain) return false;
        taken.asked = now_;
        return true;
    }

    // Has Iris send this picture here. Answers why there is nothing to see yet.
    std::string receive(iris::VideoStreamInterface& stream, const VideoServer::Wanted& wanted)
    {
        const std::string url = stream.getUrl();
        const auto& status = stream.getStatus();
        // One that a TALOS left behind sends to nobody.
        const bool elsewhere = stream.getEnabled() && url != wanted.url && (!isOurs(url) || status.connected);
        if (elsewhere) return isOurs(url) ? "Another TALOS shows this picture" : "Iris sends this picture elsewhere: " + url;

        auto [it, isNew] = taken_.try_emplace(wanted.source, Taken{isOurs(url) ? "" : url, stream.getCodec(), stream.getQuality(), {}, false});
        Taken& taken = it->second;
        const auto codec = wanted.jpeg ? iris::VideoCodec::mjpeg : iris::VideoCodec::h264;
        // First where to, and only when Iris has understood that, go. Everything may get lost on the way, so it is said again.
        if (url != wanted.url || stream.getCodec() != codec || stream.getQuality() != iris::VideoQuality::fastGood) {
            if (!mayAsk(taken)) return "Asking Iris for the picture";
            stream.setNextUrl(wanted.url);
            stream.setNextCodec(codec);
            stream.setNextQuality(iris::VideoQuality::fastGood); // with a whole picture every 2 s
            taken.set = false;
            return "Asking Iris for the picture";
        }
        if (!stream.getEnabled()) {
            if (!std::exchange(taken.set, true)) taken.asked.reset(); // they have just arrived, so go on at once
            if (mayAsk(taken)) stream.setNextEnabled(true);
            return status.error.empty() ? "Asking Iris for the picture" : "Iris: " + status.error;
        }
        if (status.connected) return {};
        return status.error.empty() ? "Waiting for the first picture" : "Iris: " + status.error;
    }

    // Switches it off, and puts back what Iris had. True when that is done.
    bool giveBack(iris::VideoStreamInterface& stream, Taken& taken)
    {
        if (!isOurs(stream.getUrl())) return true;
        if (stream.getEnabled()) {
            if (mayAsk(taken)) stream.setNextEnabled(false);
            return false;
        }
        if (!taken.url.empty()) stream.setNextUrl(taken.url);
        stream.setNextCodec(taken.codec);
        stream.setNextQuality(taken.quality);
        return true;
    }

    // The cameras of a TALOS that has ended are gone with it. But the picture of the window and of Iris' own camera would be made for ever.
    void stopLeftOvers(const std::map<std::string, iris::VideoStreamInterface*>& there)
    {
        for (const auto& [name, stream] : there) {
            const bool left = stream->getEnabled() && isOurs(stream->getUrl()) && !stream->getStatus().connected && !taken_.count(name);
            if (!left) {
                left_.erase(name);
            } else if ((now_ - left_.try_emplace(name, now_).first->second).toSeconds() > kAbandoned) {
                stream->setNextEnabled(false);
                left_[name] = now_;
            }
        }
    }

    // The views first, as those are what was asked for.
    void tellSources(const std::map<std::string, iris::VideoStreamInterface*>& there)
    {
        NameList names;
        for (const auto& [name, _] : there)
            if (name != "free" && name != "window") names.push_back(name);
        for (const char* name : {"free", "window"})
            if (there.count(name)) names.push_back(name);
        if (names != names_) setNextSources(names_ = names);
    }

    std::shared_ptr<spdlog::logger> log_;
    std::shared_ptr<sen::Subscription<iris::VideoStreamInterface>> streams_;
    std::unique_ptr<VideoServer> server_;
    std::map<std::string, Taken> taken_;
    std::map<std::string, sen::TimeStamp> left_; // since when
    NameList names_;
    sen::TimeStamp now_;
};

SEN_EXPORT_CLASS(VideoManagerImpl)

} // namespace talos
