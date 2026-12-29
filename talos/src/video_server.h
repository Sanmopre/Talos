#pragma once

#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace talos {

// Takes video streams in over TCP, one port for each, and hands their pictures out over HTTP. Has a thread of its own, so that
// no picture waits for the simulation. It knows nothing of sen.
class VideoServer {
public:
    struct Settings {
        std::string listenAddress;
        std::uint16_t pagePort = 0; // or the next free one
        std::string irisAddress;
        std::uint16_t firstIrisPort = 0;
    };
    // A picture that somebody watches.
    struct Wanted {
        std::string source;
        std::string url;   // where it has to be sent
        bool jpeg = false; // somebody who watches cannot show H.264
    };

    // Throws std::runtime_error if it cannot listen.
    explicit VideoServer(const Settings& settings);
    ~VideoServer();
    VideoServer(const VideoServer&) = delete;
    VideoServer& operator=(const VideoServer&) = delete;

    std::uint16_t port() const;
    std::vector<Wanted> wanted() const;
    // Tells those who watch why they see nothing. Empty when all is well.
    void tell(const std::string& source, const std::string& note);

private:
    class Loop;
    std::unique_ptr<Loop> loop_;
};

} // namespace talos
